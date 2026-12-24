/*
 * Bittorrent Client using Qt and libtorrent.
 * Copyright (C) 2021-2026  Vladimir Golovnev <glassez@yandex.ru>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 *
 * In addition, as a special exception, the copyright holders give permission to
 * link this program with the OpenSSL project's "OpenSSL" library (or with
 * modified versions of it that use the same license as the "OpenSSL" library),
 * and distribute the linked executables. You must obey the GNU General Public
 * License in all respects for all of the code used other than "OpenSSL".  If you
 * modify file(s), you may extend this exception to your version of the file(s),
 * but you are not obligated to do so. If you do not wish to do so, delete this
 * exception statement from your version.
 */

#include "dbresumedatastorage.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <queue>
#include <utility>
#include <vector>

#include <libtorrent/bdecode.hpp>
#include <libtorrent/bencode.hpp>
#include <libtorrent/entry.hpp>
#include <libtorrent/read_resume_data.hpp>
#include <libtorrent/torrent_info.hpp>
#include <libtorrent/version.hpp>
#include <libtorrent/write_resume_data.hpp>
#if LIBTORRENT_VERSION_NUM >= 20100
#include <libtorrent/load_torrent.hpp>
#endif

#include <QByteArray>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QDebug>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QMutexLocker>
#include <QScopeGuard>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QThread>
#include <QWaitCondition>

#include "base/exceptions.h"
#include "base/global.h"
#include "base/logger.h"
#include "base/path.h"
#include "base/preferences.h"
#include "base/profile.h"
#include "base/utils/fs.h"
#include "base/utils/sslkey.h"
#include "base/utils/string.h"
#include "infohash.h"
#include "loadtorrentparams.h"

using namespace Qt::Literals::StringLiterals;
using namespace std::chrono_literals;

namespace
{
    const auto SAVE_RETRY_INTERVAL = 10s;

    const QString DB_CONNECTION_NAME = u"ResumeDataStorage"_s;

    const int DB_VERSION = 10;

    const QString DB_TABLE_META = u"meta"_s;
    const QString DB_TABLE_TORRENTS = u"torrents"_s;

    const QString META_VERSION = u"version"_s;

    // SQLite's result codes SQLITE_CORRUPT, SQLITE_IOERR_READ and SQLITE_CONSTRAINT
    const int DB_ERROR_DAMAGED_PAGE = 11;
    const int DB_ERROR_UNREADABLE_PAGE = 266;
    const int DB_ERROR_CONSTRAINT = 19;

    using namespace BitTorrent;

    struct TorrentRow
    {
        qint64 number = 0;
        TorrentID torrentID;
        int queuePosition = -1;
    };

    class Job
    {
    public:
        virtual ~Job() = default;
        virtual QSqlError perform(QSqlDatabase db) = 0;
        virtual void removeImportedFiles([[maybe_unused]] const Path &importDir) const {}
        virtual TorrentID torrentID() const { return {}; }
    };

    class StoreJob final : public Job
    {
    public:
        StoreJob(const TorrentID &torrentID, LoadTorrentParams resumeData);
        QSqlError perform(QSqlDatabase db) override;
        TorrentID torrentID() const override;

    private:
        const TorrentID m_torrentID;
        const LoadTorrentParams m_resumeData;
    };

    class RemoveJob final : public Job
    {
    public:
        explicit RemoveJob(const TorrentID &torrentID);
        QSqlError perform(QSqlDatabase db) override;
        void removeImportedFiles(const Path &importDir) const override;
        TorrentID torrentID() const override;

    private:
        const TorrentID m_torrentID;
    };

    class StoreQueueJob final : public Job
    {
    public:
        explicit StoreQueueJob(const QList<TorrentID> &queue);
        QSqlError perform(QSqlDatabase db) override;

    private:
        const QList<TorrentID> m_queue;
    };

    class FinishImportJob final : public Job
    {
    public:
        QSqlError perform(QSqlDatabase db) override;
    };

    struct Column
    {
        QString name;
        QString placeholder;
    };

    Column makeColumn(const QString &columnName)
    {
        return {.name = columnName, .placeholder = (u':' + columnName)};
    }

    const Column DB_COLUMN_ID = makeColumn(u"id"_s);
    const Column DB_COLUMN_TORRENT_ID = makeColumn(u"torrent_id"_s);
    const Column DB_COLUMN_QUEUE_POSITION = makeColumn(u"queue_position"_s);
    const Column DB_COLUMN_NAME = makeColumn(u"name"_s);
    const Column DB_COLUMN_CATEGORY = makeColumn(u"category"_s);
    const Column DB_COLUMN_TAGS = makeColumn(u"tags"_s);
    const Column DB_COLUMN_COMMENT = makeColumn(u"comment"_s);
    const Column DB_COLUMN_TARGET_SAVE_PATH = makeColumn(u"target_save_path"_s);
    const Column DB_COLUMN_DOWNLOAD_PATH = makeColumn(u"download_path"_s);
    const Column DB_COLUMN_CONTENT_LAYOUT = makeColumn(u"content_layout"_s);
    const Column DB_COLUMN_RATIO_LIMIT = makeColumn(u"ratio_limit"_s);
    const Column DB_COLUMN_SEEDING_TIME_LIMIT = makeColumn(u"seeding_time_limit"_s);
    const Column DB_COLUMN_INACTIVE_SEEDING_TIME_LIMIT = makeColumn(u"inactive_seeding_time_limit"_s);
    const Column DB_COLUMN_SHARE_LIMITS_MODE = makeColumn(u"share_limits_mode"_s);
    const Column DB_COLUMN_SHARE_LIMIT_ACTION = makeColumn(u"share_limit_action"_s);
    const Column DB_COLUMN_HAS_OUTER_PIECES_PRIORITY = makeColumn(u"has_outer_pieces_priority"_s);
    const Column DB_COLUMN_HAS_SEED_STATUS = makeColumn(u"has_seed_status"_s);
    const Column DB_COLUMN_OPERATING_MODE = makeColumn(u"operating_mode"_s);
    const Column DB_COLUMN_STOPPED = makeColumn(u"stopped"_s);
    const Column DB_COLUMN_STOP_CONDITION = makeColumn(u"stop_condition"_s);
    const Column DB_COLUMN_SSL_CERTIFICATE = makeColumn(u"ssl_certificate"_s);
    const Column DB_COLUMN_SSL_PRIVATE_KEY = makeColumn(u"ssl_private_key"_s);
    const Column DB_COLUMN_SSL_DH_PARAMS = makeColumn(u"ssl_dh_params"_s);
    const Column DB_COLUMN_RESUMEDATA = makeColumn(u"libtorrent_resume_data"_s);
    const Column DB_COLUMN_METADATA = makeColumn(u"metadata"_s);
    const Column DB_COLUMN_VALUE = makeColumn(u"value"_s);

    template <typename LTStr>
    QString fromLTString(const LTStr &str)
    {
        return QString::fromUtf8(str.data(), static_cast<qsizetype>(str.size()));
    }

    QString quoted(const QString &name)
    {
        const QChar quote = u'`';
        return (quote + name + quote);
    }

    QString makeCreateTableStatement(const QString &tableName, const QStringList &items)
    {
        return u"CREATE TABLE %1 (%2)"_s.arg(quoted(tableName), items.join(u','));
    }

    std::pair<QString, QString> joinColumns(const QList<Column> &columns)
    {
        qsizetype namesSize = columns.size();
        qsizetype valuesSize = columns.size();
        for (const Column &column : columns)
        {
            namesSize += column.name.size() + 2;
            valuesSize += column.placeholder.size();
        }

        QString names;
        names.reserve(namesSize);
        QString values;
        values.reserve(valuesSize);
        for (const Column &column : columns)
        {
            names.append(quoted(column.name) + u',');
            values.append(column.placeholder + u',');
        }
        names.chop(1);
        values.chop(1);

        return std::make_pair(names, values);
    }

    QString makeInsertStatement(const QString &tableName, const QList<Column> &columns)
    {
        const auto [names, values] = joinColumns(columns);
        return u"INSERT INTO %1 (%2) VALUES (%3)"_s
                .arg(quoted(tableName), names, values);
    }

    QString makeUpdateStatement(const QString &tableName, const QList<Column> &columns)
    {
        const auto [names, values] = joinColumns(columns);
        return u"UPDATE %1 SET (%2) = (%3)"_s
                .arg(quoted(tableName), names, values);
    }

    QString makeOnConflictUpdateStatement(const Column &constraint, const QList<Column> &columns)
    {
        const auto [names, values] = joinColumns(columns);
        return u" ON CONFLICT (%1) DO UPDATE SET (%2) = (%3)"_s
                .arg(quoted(constraint.name), names, values);
    }

    QString makeColumnDefinition(const Column &column, const QString &definition)
    {
        return u"%1 %2"_s.arg(quoted(column.name), definition);
    }

    bool isDamageError(const QSqlError &error)
    {
        const int code = error.nativeErrorCode().toInt();
        return ((code & 0xFF) == DB_ERROR_DAMAGED_PAGE) || (code == DB_ERROR_UNREADABLE_PAGE);
    }

    void removeDB(const Path &dbPath)
    {
        // SQLite leaves its two other files behind on a full disk, or when the program is killed
        for (const QString &suffix : {QString(), u"-wal"_s, u"-shm"_s})
            std::ignore = Utils::Fs::removeFile(dbPath + suffix);
    }

    // For a damaged database: a query for all rows ends at the first damaged page,
    // or a damaged page leads it to the wrong rows, so this asks for each row on its own
    QList<TorrentRow> findRows(QSqlQuery &query)
    {
        const QString table = quoted(DB_TABLE_TORRENTS);
        const QString numberColumn = quoted(DB_COLUMN_ID.name);
        const QString torrentIDColumn = quoted(DB_COLUMN_TORRENT_ID.name);

        // The index of the torrent IDs, read from both ends, tells the last number. It also has torrents that can't be read.
        QList<TorrentRow> indexedRows;
        qint64 lastNumber = 0;
        for (const QString &order : {torrentIDColumn, QString(torrentIDColumn + u" DESC")})
        {
            query.exec(u"SELECT %1, %2 FROM %3 ORDER BY %4;"_s.arg(numberColumn, torrentIDColumn, table, order));
            while (!QThread::currentThread()->isInterruptionRequested() && query.next())
            {
                indexedRows.append({.number = query.value(0).toLongLong(), .torrentID = TorrentID::fromString(query.value(1).toString())});
                lastNumber = std::max(lastNumber, indexedRows.last().number);
            }
        }

        query.prepare(u"SELECT %1, %2 FROM %3 WHERE %4 = %5;"_s
                .arg(torrentIDColumn, quoted(DB_COLUMN_QUEUE_POSITION.name), table, numberColumn, DB_COLUMN_ID.placeholder));

        // a damaged index can have numbers that never existed, or lack the last ones
        lastNumber = std::min<qint64>(lastNumber, 1'000'000);
        QHash<TorrentID, TorrentRow> foundRows;
        for (qint64 number = 1; (number <= (lastNumber + 100'000)) && !QThread::currentThread()->isInterruptionRequested(); ++number)
        {
            query.bindValue(DB_COLUMN_ID.placeholder, number);
            if (!query.exec() || !query.next())
                continue;

            const auto torrentID = TorrentID::fromString(query.value(0).toString());
            foundRows.insert(torrentID, {.number = number, .torrentID = torrentID, .queuePosition = query.value(1).toInt()});
            lastNumber = std::max(lastNumber, number);
        }

        QList<TorrentRow> rows = foundRows.values();
        std::ranges::sort(rows, {}, [](const TorrentRow &row) { return std::pair(row.queuePosition, row.number); });

        // loading the torrents that can't be read gives each one a message
        for (const TorrentRow &row : asConst(indexedRows))
        {
            if (foundRows.contains(row.torrentID))
                continue;

            foundRows.insert(row.torrentID, row);
            rows.append(row);
        }

        return rows;
    }
}

namespace BitTorrent
{
    class DBResumeDataStorage::Worker final : public QThread
    {
        Q_DISABLE_COPY_MOVE(Worker)

    public:
        Worker(const Path &dbPath, QReadWriteLock &dbLock, QObject *parent = nullptr);

        void run() override;
        void requestInterruption();
        bool isSavingDelayed() const;

        void store(const TorrentID &id, LoadTorrentParams resumeData);
        void remove(const TorrentID &id);
        void storeQueue(const QList<TorrentID> &queue);
        void finishImport();
        void check();
        void repair();

    private:
        void addJob(std::unique_ptr<Job> job);
        bool performJobs(QSqlDatabase db, std::vector<std::unique_ptr<Job>> &jobs, qsizetype count);
        void checkDB(QSqlDatabase db) const;
        void repairDB(QSqlDatabase db);
        QSet<TorrentID> copyTorrents(QSqlDatabase db, const Path &newPath) const;

        const QString m_connectionName = u"ResumeDataStorageWorker"_s;
        const Path m_path;
        QReadWriteLock &m_dbLock;

        std::atomic_bool m_isSavingDelayed = false;
        std::queue<std::unique_ptr<Job>> m_jobs;
        std::function<void (QSqlDatabase db)> m_task;
        QMutex m_jobsMutex;
        QWaitCondition m_waitCondition;
        QSet<TorrentID> m_unsavedTorrents;
    };
}

BitTorrent::DBResumeDataStorage::DBResumeDataStorage(const Path &dbPath, QObject *parent)
    : ResumeDataStorage(dbPath, parent)
{
    auto connectionGuard = qScopeGuard([] { QSqlDatabase::removeDatabase(DB_CONNECTION_NAME); });

    // an interrupted repair can have left it, and a later start without this database would use it
    removeDB(dbPath + u".new"_s);

    auto db = QSqlDatabase::addDatabase(u"QSQLITE"_s, DB_CONNECTION_NAME);
    db.setDatabaseName(dbPath.data());

    try
    {
        if (!db.open())
            throw RuntimeError(db.lastError().text());

        if (!db.tables().contains(DB_TABLE_TORRENTS))
        {
            createDB(db);
        }
        else
        {
            const int dbVersion = (!db.record(DB_TABLE_TORRENTS).contains(DB_COLUMN_DOWNLOAD_PATH.name) ? 1 : currentDBVersion());
            if (dbVersion < DB_VERSION)
                updateDB(dbVersion);
        }
    }
    catch (const RuntimeError &err)
    {
        throw RuntimeError(tr("Couldn't open the resume data database. File: \"%1\". Error: %2").arg(dbPath.toString(), err.message()));
    }

    m_asyncWorker = new Worker(dbPath, m_dbLock, this);
    m_asyncWorker->start();

    connectionGuard.dismiss();
}

BitTorrent::DBResumeDataStorage::~DBResumeDataStorage()
{
    stopLoading();

    m_asyncWorker->requestInterruption();
    m_asyncWorker->wait();
    QSqlDatabase::removeDatabase(DB_CONNECTION_NAME);
}

QList<BitTorrent::TorrentID> BitTorrent::DBResumeDataStorage::registeredTorrents() const
{
    const auto selectTorrentIDStatement = u"SELECT %1 FROM %2 ORDER BY %3;"_s
            .arg(quoted(DB_COLUMN_TORRENT_ID.name), quoted(DB_TABLE_TORRENTS), quoted(DB_COLUMN_QUEUE_POSITION.name));

    auto db = QSqlDatabase::database(DB_CONNECTION_NAME);
    QSqlQuery query {db};

    if (!query.exec(selectTorrentIDStatement))
        throw RuntimeError(query.lastError().text());

    QList<TorrentID> registeredTorrents;
    registeredTorrents.reserve(query.size());
    while (query.next())
        registeredTorrents.append(BitTorrent::TorrentID::fromString(query.value(0).toString()));

    return registeredTorrents;
}

BitTorrent::LoadResumeDataResult BitTorrent::DBResumeDataStorage::load(const TorrentID &id) const
{
    const QString selectTorrentStatement = u"SELECT * FROM %1 WHERE %2 = %3;"_s
        .arg(quoted(DB_TABLE_TORRENTS), quoted(DB_COLUMN_TORRENT_ID.name), DB_COLUMN_TORRENT_ID.placeholder);

    auto db = QSqlDatabase::database(DB_CONNECTION_NAME);
    QSqlQuery query {db};
    try
    {
        if (!query.prepare(selectTorrentStatement))
            throw RuntimeError(query.lastError().text());

        query.bindValue(DB_COLUMN_TORRENT_ID.placeholder, id.toString());
        if (!query.exec())
            throw RuntimeError(query.lastError().text());

        if (!query.next())
            throw RuntimeError(tr("Not found."));
    }
    catch (const RuntimeError &err)
    {
        return nonstd::unexpected(tr("Couldn't load resume data of torrent '%1'. Error: %2")
            .arg(id.toString(), err.message()));
    }

    return parseQueryResultRow(query);
}

void BitTorrent::DBResumeDataStorage::store(const TorrentID &id, LoadTorrentParams resumeData) const
{
    m_asyncWorker->store(id, std::move(resumeData));
}

void BitTorrent::DBResumeDataStorage::remove(const BitTorrent::TorrentID &id) const
{
    m_asyncWorker->remove(id);
}

void BitTorrent::DBResumeDataStorage::storeQueue(const QList<TorrentID> &queue) const
{
    m_asyncWorker->storeQueue(queue);
}

bool BitTorrent::DBResumeDataStorage::isSavingDelayed() const
{
    return m_asyncWorker->isSavingDelayed();
}

bool BitTorrent::DBResumeDataStorage::isImportPending() const
{
    QSqlQuery query {QSqlDatabase::database(DB_CONNECTION_NAME)};
    if (!query.exec(u"PRAGMA user_version;"_s) || !query.next())
        throw RuntimeError(query.lastError().text());

    return (query.value(0).toInt() == 1);
}

void BitTorrent::DBResumeDataStorage::finishImport() const
{
    m_asyncWorker->finishImport();
}

void BitTorrent::DBResumeDataStorage::check() const
{
    m_asyncWorker->check();
}

void BitTorrent::DBResumeDataStorage::repair() const
{
    // the file can't be renamed while it is open
    QSqlDatabase::database(DB_CONNECTION_NAME, false).close();
    m_asyncWorker->repair();
}

void BitTorrent::DBResumeDataStorage::doLoadAll() const
{
    const QString connectionName = u"ResumeDataStorageLoadAll"_s;
    bool isDamaged = false;

    {
        auto db = QSqlDatabase::addDatabase(u"QSQLITE"_s, connectionName);
        db.setDatabaseName(path().data());
        if (!db.open())
            throw RuntimeError(db.lastError().text());

        QSqlQuery query {db};
        query.setForwardOnly(true);

        const QReadLocker locker {&m_dbLock};

        // The first query reads the index of the torrent IDs, and the second one that of the queue.
        // Each of them has every torrent once, unless it is damaged.
        qint64 torrentsCount = 0;
        QList<TorrentRow> rows;
        QSet<TorrentID> torrentIDs;
        if (query.exec(u"SELECT COUNT(%1) FROM %2;"_s.arg(quoted(DB_COLUMN_TORRENT_ID.name), quoted(DB_TABLE_TORRENTS))) && query.next())
        {
            torrentsCount = query.value(0).toLongLong();

            query.exec(u"SELECT %1, %2 FROM %3 ORDER BY %4;"_s
                    .arg(quoted(DB_COLUMN_ID.name), quoted(DB_COLUMN_TORRENT_ID.name), quoted(DB_TABLE_TORRENTS), quoted(DB_COLUMN_QUEUE_POSITION.name)));
            while (!QThread::currentThread()->isInterruptionRequested() && query.next())
            {
                rows.append({.number = query.value(0).toLongLong(), .torrentID = TorrentID::fromString(query.value(1).toString())});
                torrentIDs.insert(rows.last().torrentID);
            }
        }

        const QSqlError error = query.lastError();
        const bool isComplete = !error.isValid() && (rows.size() == torrentsCount) && (torrentIDs.size() == torrentsCount);
        if (!isComplete && !QThread::currentThread()->isInterruptionRequested())
        {
            LogMsg(tr("Reading the resume data database failed. File: \"%1\". Error: %2")
                    .arg(path().toString(), (error.isValid() ? error.text() : tr("Its indexes don't have the same torrents."))), Log::CRITICAL);
            isDamaged = !error.isValid() || isDamageError(error);
            rows = findRows(query);
        }

        QList<TorrentID> registeredTorrents;
        registeredTorrents.reserve(rows.size());
        for (const TorrentRow &row : asConst(rows))
            registeredTorrents.append(row.torrentID);

        emit const_cast<DBResumeDataStorage *>(this)->loadStarted(registeredTorrents);

        query.prepare(u"SELECT * FROM %1 WHERE %2 = %3;"_s
                .arg(quoted(DB_TABLE_TORRENTS), quoted(DB_COLUMN_ID.name), DB_COLUMN_ID.placeholder));
        for (const TorrentRow &row : asConst(rows))
        {
            if (QThread::currentThread()->isInterruptionRequested())
                break;

            query.bindValue(DB_COLUMN_ID.placeholder, row.number);
            if (query.exec() && query.next())
            {
                onResumeDataLoaded(row.torrentID, parseQueryResultRow(query));
            }
            else
            {
                isDamaged = isDamaged || isDamageError(query.lastError());
                onResumeDataLoaded(row.torrentID, nonstd::unexpected(query.lastError().isValid() ? query.lastError().text() : tr("Not found.")));
            }
        }
    }

    if (isDamaged)
        emit const_cast<DBResumeDataStorage *>(this)->damageDetected();
    emit const_cast<DBResumeDataStorage *>(this)->loadFinished();

    QSqlDatabase::removeDatabase(connectionName);
}

int BitTorrent::DBResumeDataStorage::currentDBVersion() const
{
    const auto selectDBVersionStatement = u"SELECT %1 FROM %2 WHERE %3 = %4;"_s
            .arg(quoted(DB_COLUMN_VALUE.name), quoted(DB_TABLE_META), quoted(DB_COLUMN_NAME.name), DB_COLUMN_NAME.placeholder);

    auto db = QSqlDatabase::database(DB_CONNECTION_NAME);
    QSqlQuery query {db};

    if (!query.prepare(selectDBVersionStatement))
        throw RuntimeError(query.lastError().text());

    query.bindValue(DB_COLUMN_NAME.placeholder, META_VERSION);

    const QReadLocker locker {&m_dbLock};

    if (!query.exec())
        throw RuntimeError(query.lastError().text());

    if (!query.next())
        throw RuntimeError(tr("Database is corrupted."));

    bool ok;
    const int dbVersion = query.value(0).toInt(&ok);
    if (!ok)
        throw RuntimeError(tr("Database is corrupted."));

    return dbVersion;
}

void BitTorrent::DBResumeDataStorage::createDB(QSqlDatabase db) const
{
    try
    {
        enableWALMode(db);
    }
    catch (const RuntimeError &err)
    {
        LogMsg(tr("Couldn't enable Write-Ahead Logging (WAL) journaling mode. Error: %1.")
               .arg(err.message()), Log::WARNING);
    }

    if (!db.transaction())
        throw RuntimeError(db.lastError().text());

    QSqlQuery query {db};

    try
    {
        const QStringList tableMetaItems = {
            makeColumnDefinition(DB_COLUMN_ID, u"INTEGER PRIMARY KEY"_s),
            makeColumnDefinition(DB_COLUMN_NAME, u"TEXT NOT NULL UNIQUE"_s),
            makeColumnDefinition(DB_COLUMN_VALUE, u"BLOB"_s)
        };
        const QString createTableMetaQuery = makeCreateTableStatement(DB_TABLE_META, tableMetaItems);
        if (!query.exec(createTableMetaQuery))
            throw RuntimeError(query.lastError().text());

        const QString insertMetaVersionQuery = makeInsertStatement(DB_TABLE_META, {DB_COLUMN_NAME, DB_COLUMN_VALUE});
        if (!query.prepare(insertMetaVersionQuery))
            throw RuntimeError(query.lastError().text());

        query.bindValue(DB_COLUMN_NAME.placeholder, META_VERSION);
        query.bindValue(DB_COLUMN_VALUE.placeholder, DB_VERSION);

        if (!query.exec())
            throw RuntimeError(query.lastError().text());

        const QStringList tableTorrentsItems = {
            makeColumnDefinition(DB_COLUMN_ID, u"INTEGER PRIMARY KEY"_s),
            makeColumnDefinition(DB_COLUMN_TORRENT_ID, u"BLOB NOT NULL UNIQUE"_s),
            makeColumnDefinition(DB_COLUMN_QUEUE_POSITION, u"INTEGER NOT NULL DEFAULT -1"_s),
            makeColumnDefinition(DB_COLUMN_NAME, u"TEXT"_s),
            makeColumnDefinition(DB_COLUMN_CATEGORY, u"TEXT"_s),
            makeColumnDefinition(DB_COLUMN_TAGS, u"TEXT"_s),
            makeColumnDefinition(DB_COLUMN_COMMENT, u"TEXT"_s),
            makeColumnDefinition(DB_COLUMN_TARGET_SAVE_PATH, u"TEXT"_s),
            makeColumnDefinition(DB_COLUMN_DOWNLOAD_PATH, u"TEXT"_s),
            makeColumnDefinition(DB_COLUMN_CONTENT_LAYOUT, u"TEXT NOT NULL"_s),
            makeColumnDefinition(DB_COLUMN_RATIO_LIMIT, u"INTEGER NOT NULL"_s),
            makeColumnDefinition(DB_COLUMN_SEEDING_TIME_LIMIT, u"INTEGER NOT NULL"_s),
            makeColumnDefinition(DB_COLUMN_INACTIVE_SEEDING_TIME_LIMIT, u"INTEGER NOT NULL"_s),
            makeColumnDefinition(DB_COLUMN_SHARE_LIMITS_MODE, u"TEXT NOT NULL DEFAULT `Default`"_s),
            makeColumnDefinition(DB_COLUMN_SHARE_LIMIT_ACTION, u"TEXT NOT NULL DEFAULT `Default`"_s),
            makeColumnDefinition(DB_COLUMN_HAS_OUTER_PIECES_PRIORITY, u"INTEGER NOT NULL"_s),
            makeColumnDefinition(DB_COLUMN_HAS_SEED_STATUS, u"INTEGER NOT NULL"_s),
            makeColumnDefinition(DB_COLUMN_OPERATING_MODE, u"TEXT NOT NULL"_s),
            makeColumnDefinition(DB_COLUMN_STOPPED, u"INTEGER NOT NULL"_s),
            makeColumnDefinition(DB_COLUMN_STOP_CONDITION, u"TEXT NOT NULL DEFAULT `None`"_s),
            makeColumnDefinition(DB_COLUMN_SSL_CERTIFICATE, u"TEXT"_s),
            makeColumnDefinition(DB_COLUMN_SSL_PRIVATE_KEY, u"TEXT"_s),
            makeColumnDefinition(DB_COLUMN_SSL_DH_PARAMS, u"TEXT"_s),
            makeColumnDefinition(DB_COLUMN_RESUMEDATA, u"BLOB NOT NULL"_s),
            makeColumnDefinition(DB_COLUMN_METADATA, u"BLOB"_s)
        };
        const QString createTableTorrentsQuery = makeCreateTableStatement(DB_TABLE_TORRENTS, tableTorrentsItems);
        if (!query.exec(createTableTorrentsQuery))
            throw RuntimeError(query.lastError().text());

        const QString torrentsQueuePositionIndexName = u"%1_%2_INDEX"_s.arg(DB_TABLE_TORRENTS, DB_COLUMN_QUEUE_POSITION.name);
        const QString createTorrentsQueuePositionIndexQuery = u"CREATE INDEX %1 ON %2 (%3)"_s
                .arg(quoted(torrentsQueuePositionIndexName), quoted(DB_TABLE_TORRENTS), quoted(DB_COLUMN_QUEUE_POSITION.name));
        if (!query.exec(createTorrentsQueuePositionIndexQuery))
            throw RuntimeError(query.lastError().text());

        // 1 until the torrents of the previous storage are imported
        if (!query.exec(u"PRAGMA user_version = 1;"_s))
            throw RuntimeError(query.lastError().text());

        if (!db.commit())
            throw RuntimeError(db.lastError().text());
    }
    catch (const RuntimeError &)
    {
        db.rollback();
        throw;
    }
}

void BitTorrent::DBResumeDataStorage::updateDB(const int fromVersion) const
{
    Q_ASSERT(fromVersion > 0);
    Q_ASSERT(fromVersion != DB_VERSION);

    auto db = QSqlDatabase::database(DB_CONNECTION_NAME);

    const QWriteLocker locker {&m_dbLock};

    if (!db.transaction())
        throw RuntimeError(db.lastError().text());

    QSqlQuery query {db};

    try
    {
        const auto addColumn = [&query](const QString &table, const Column &column, const QString &definition)
        {
            const auto testQuery = u"SELECT COUNT(%1) FROM %2;"_s.arg(quoted(column.name), quoted(table));
            if (query.exec(testQuery))
                return;

            const auto alterTableQuery = u"ALTER TABLE %1 ADD %2"_s.arg(quoted(table), makeColumnDefinition(column, definition));
            if (!query.exec(alterTableQuery))
                throw RuntimeError(query.lastError().text());
        };

        if (fromVersion <= 1)
            addColumn(DB_TABLE_TORRENTS, DB_COLUMN_DOWNLOAD_PATH, u"TEXT"_s);

        if (fromVersion <= 2)
            addColumn(DB_TABLE_TORRENTS, DB_COLUMN_STOP_CONDITION, u"TEXT NOT NULL DEFAULT `None`"_s);

        if (fromVersion <= 3)
        {
            const QString torrentsQueuePositionIndexName = u"%1_%2_INDEX"_s.arg(DB_TABLE_TORRENTS, DB_COLUMN_QUEUE_POSITION.name);
            const QString createTorrentsQueuePositionIndexQuery = u"CREATE INDEX IF NOT EXISTS %1 ON %2 (%3)"_s
                    .arg(quoted(torrentsQueuePositionIndexName), quoted(DB_TABLE_TORRENTS), quoted(DB_COLUMN_QUEUE_POSITION.name));
            if (!query.exec(createTorrentsQueuePositionIndexQuery))
                throw RuntimeError(query.lastError().text());
        }

        if (fromVersion <= 4)
            addColumn(DB_TABLE_TORRENTS, DB_COLUMN_INACTIVE_SEEDING_TIME_LIMIT, u"INTEGER NOT NULL DEFAULT -2"_s);

        if (fromVersion <= 5)
        {
            addColumn(DB_TABLE_TORRENTS, DB_COLUMN_SSL_CERTIFICATE, u"TEXT"_s);
            addColumn(DB_TABLE_TORRENTS, DB_COLUMN_SSL_PRIVATE_KEY, u"TEXT"_s);
            addColumn(DB_TABLE_TORRENTS, DB_COLUMN_SSL_DH_PARAMS, u"TEXT"_s);
        }

        if (fromVersion <= 6)
            addColumn(DB_TABLE_TORRENTS, DB_COLUMN_SHARE_LIMIT_ACTION, u"TEXT NOT NULL DEFAULT `Default`"_s);

        if (fromVersion == 7)
        {
            const QString TEMP_COLUMN_NAME = DB_COLUMN_SHARE_LIMIT_ACTION.name + u"_temp";

            auto queryStr = u"ALTER TABLE %1 ADD %2 %3"_s
                    .arg(quoted(DB_TABLE_TORRENTS), TEMP_COLUMN_NAME, u"TEXT NOT NULL DEFAULT `Default`");
            if (!query.exec(queryStr))
                throw RuntimeError(query.lastError().text());

            queryStr = u"UPDATE %1 SET %2 = %3"_s
                    .arg(quoted(DB_TABLE_TORRENTS), quoted(TEMP_COLUMN_NAME), quoted(DB_COLUMN_SHARE_LIMIT_ACTION.name));
            if (!query.exec(queryStr))
                throw RuntimeError(query.lastError().text());

            queryStr = u"ALTER TABLE %1 DROP %2"_s.arg(quoted(DB_TABLE_TORRENTS), quoted(DB_COLUMN_SHARE_LIMIT_ACTION.name));
            if (!query.exec(queryStr))
                throw RuntimeError(query.lastError().text());

            queryStr = u"ALTER TABLE %1 RENAME %2 TO %3"_s
                    .arg(quoted(DB_TABLE_TORRENTS), quoted(TEMP_COLUMN_NAME), quoted(DB_COLUMN_SHARE_LIMIT_ACTION.name));
            if (!query.exec(queryStr))
                throw RuntimeError(query.lastError().text());
        }

        if (fromVersion <= 8)
            addColumn(DB_TABLE_TORRENTS, DB_COLUMN_COMMENT, u"TEXT"_s);

        if (fromVersion <= 9)
            addColumn(DB_TABLE_TORRENTS, DB_COLUMN_SHARE_LIMITS_MODE, u"TEXT NOT NULL DEFAULT `Default`"_s);

        const QString updateMetaVersionQuery = makeUpdateStatement(DB_TABLE_META, {DB_COLUMN_NAME, DB_COLUMN_VALUE});
        if (!query.prepare(updateMetaVersionQuery))
            throw RuntimeError(query.lastError().text());

        query.bindValue(DB_COLUMN_NAME.placeholder, META_VERSION);
        query.bindValue(DB_COLUMN_VALUE.placeholder, DB_VERSION);

        if (!query.exec())
            throw RuntimeError(query.lastError().text());

        if (!db.commit())
            throw RuntimeError(db.lastError().text());
    }
    catch (const RuntimeError &)
    {
        db.rollback();
        throw;
    }
}

void BitTorrent::DBResumeDataStorage::enableWALMode(QSqlDatabase db) const
{
    QSqlQuery query {db};

    if (!query.exec(u"PRAGMA journal_mode = WAL;"_s))
        throw RuntimeError(query.lastError().text());

    if (!query.next())
        throw RuntimeError(tr("Couldn't obtain query result."));

    const QString result = query.value(0).toString();
    if (result.compare(u"WAL"_s, Qt::CaseInsensitive) != 0)
        throw RuntimeError(tr("WAL mode is probably unsupported due to filesystem limitations."));
}

LoadResumeDataResult DBResumeDataStorage::parseQueryResultRow(const QSqlQuery &query) const
{
    LoadTorrentParams resumeData;
    resumeData.name = query.value(DB_COLUMN_NAME.name).toString();
    resumeData.category = query.value(DB_COLUMN_CATEGORY.name).toString();
    resumeData.comment = query.value(DB_COLUMN_COMMENT.name).toString();
    const QString tagsData = query.value(DB_COLUMN_TAGS.name).toString();
    if (!tagsData.isEmpty())
    {
        const QStringList tagList = tagsData.split(u',');
        resumeData.tags.insert(tagList.cbegin(), tagList.cend());
    }
    resumeData.hasFinishedStatus = query.value(DB_COLUMN_HAS_SEED_STATUS.name).toBool();
    resumeData.firstLastPiecePriority = query.value(DB_COLUMN_HAS_OUTER_PIECES_PRIORITY.name).toBool();
    resumeData.shareLimits = {
        .ratioLimit = query.value(DB_COLUMN_RATIO_LIMIT.name).toInt() / 1000.0,
        .seedingTimeLimit = query.value(DB_COLUMN_SEEDING_TIME_LIMIT.name).toInt(),
        .inactiveSeedingTimeLimit = query.value(DB_COLUMN_INACTIVE_SEEDING_TIME_LIMIT.name).toInt(),
        .mode = Utils::String::toEnum(query.value(DB_COLUMN_SHARE_LIMITS_MODE.name).toString(), ShareLimitsMode::Default),
        .action = Utils::String::toEnum(query.value(DB_COLUMN_SHARE_LIMIT_ACTION.name).toString(), ShareLimitAction::Default)
    };
    resumeData.contentLayout = Utils::String::toEnum<TorrentContentLayout>(
        query.value(DB_COLUMN_CONTENT_LAYOUT.name).toString(), TorrentContentLayout::Original);
    resumeData.operatingMode = Utils::String::toEnum<TorrentOperatingMode>(
        query.value(DB_COLUMN_OPERATING_MODE.name).toString(), TorrentOperatingMode::AutoManaged);
    resumeData.stopped = query.value(DB_COLUMN_STOPPED.name).toBool();
    resumeData.stopCondition = Utils::String::toEnum(
        query.value(DB_COLUMN_STOP_CONDITION.name).toString(), Torrent::StopCondition::None);
    resumeData.sslParameters = {
        .certificate = QSslCertificate(query.value(DB_COLUMN_SSL_CERTIFICATE.name).toByteArray()),
        .privateKey = Utils::SSLKey::load(query.value(DB_COLUMN_SSL_PRIVATE_KEY.name).toByteArray()),
        .dhParams = query.value(DB_COLUMN_SSL_DH_PARAMS.name).toByteArray()
    };

    resumeData.savePath = Profile::instance()->fromPortablePath(
        Path(query.value(DB_COLUMN_TARGET_SAVE_PATH.name).toString()));
    resumeData.useAutoTMM = resumeData.savePath.isEmpty();
    if (!resumeData.useAutoTMM)
    {
        resumeData.downloadPath = Profile::instance()->fromPortablePath(
            Path(query.value(DB_COLUMN_DOWNLOAD_PATH.name).toString()));
    }

    const QByteArray bencodedResumeData = query.value(DB_COLUMN_RESUMEDATA.name).toByteArray();
    const auto *pref = Preferences::instance();
    const int bdecodeDepthLimit = pref->getBdecodeDepthLimit();
    const int bdecodeTokenLimit = pref->getBdecodeTokenLimit();

    lt::error_code ec;
    const lt::bdecode_node resumeDataRoot = lt::bdecode(bencodedResumeData, ec, nullptr, bdecodeDepthLimit, bdecodeTokenLimit);
    if (ec)
        return nonstd::unexpected(tr("Cannot parse resume data: %1").arg(QString::fromStdString(ec.message())));

    lt::add_torrent_params &p = resumeData.ltAddTorrentParams;

    p = lt::read_resume_data(resumeDataRoot, ec);
    if (ec)
        return nonstd::unexpected(tr("Cannot parse resume data: %1").arg(QString::fromStdString(ec.message())));

    if (const QByteArray bencodedMetadata = query.value(DB_COLUMN_METADATA.name).toByteArray()
            ; !bencodedMetadata.isEmpty())
    {
        const lt::bdecode_node torrentInfoRoot = lt::bdecode(bencodedMetadata, ec
                , nullptr, bdecodeDepthLimit, bdecodeTokenLimit);
        if (ec)
            return nonstd::unexpected(tr("Cannot parse torrent info: %1").arg(QString::fromStdString(ec.message())));

#if LIBTORRENT_VERSION_NUM >= 20100
        const lt::load_torrent_limits limits {
            .max_buffer_size = static_cast<int>(pref->getTorrentFileSizeLimit()),
            .max_decode_depth = bdecodeDepthLimit,
            .max_decode_tokens = bdecodeTokenLimit,
            .max_directory_depth = pref->getLoadTorrentMaxDirectoryDepth()};
        const lt::add_torrent_params atp = lt::load_torrent_parsed(torrentInfoRoot, ec, limits);
        if (ec)
            return nonstd::unexpected(tr("Cannot parse torrent info: %1").arg(QString::fromStdString(ec.message())));

        p.ti = atp.ti;
        p.creation_date = atp.creation_date;
        p.created_by = atp.created_by;
        p.comment = atp.comment;
#else
        p.ti = std::make_shared<lt::torrent_info>(torrentInfoRoot, ec);
        if (ec)
            return nonstd::unexpected(tr("Cannot parse torrent info: %1").arg(QString::fromStdString(ec.message())));
#endif
    }

    p.save_path = Profile::instance()->fromPortablePath(Path(fromLTString(p.save_path)))
            .toString().toStdString();
    if (p.save_path.empty())
        return nonstd::unexpected(tr("Corrupted resume data: %1").arg(tr("save_path is invalid")));

    if (p.flags & lt::torrent_flags::stop_when_ready)
    {
        p.flags &= ~lt::torrent_flags::stop_when_ready;
        resumeData.stopCondition = Torrent::StopCondition::FilesChecked;
    }

    return resumeData;
}

BitTorrent::DBResumeDataStorage::Worker::Worker(const Path &dbPath, QReadWriteLock &dbLock, QObject *parent)
    : QThread(parent)
    , m_path {dbPath}
    , m_dbLock {dbLock}
{
}

void BitTorrent::DBResumeDataStorage::Worker::run()
{
    {
        auto db = QSqlDatabase::addDatabase(u"QSQLITE"_s, m_connectionName);
        db.setDatabaseName(m_path.data());
        if (!db.open())
            throw RuntimeError(db.lastError().text());

        std::vector<std::unique_ptr<Job>> unsavedJobs;
        bool isLastAttempt = false;
        while (!isLastAttempt)
        {
            QMutexLocker jobsLocker {&m_jobsMutex};

            if (unsavedJobs.empty())
            {
                while (m_jobs.empty() && !m_task && !isInterruptionRequested())
                    m_waitCondition.wait(&m_jobsMutex);
            }
            else
            {
                const QDeadlineTimer nextAttempt {SAVE_RETRY_INTERVAL};
                while (!m_task && !isInterruptionRequested() && !nextAttempt.hasExpired())
                    m_waitCondition.wait(&m_jobsMutex, nextAttempt);
            }

            isLastAttempt = isInterruptionRequested();
            for (; !m_jobs.empty(); m_jobs.pop())
                unsavedJobs.push_back(std::move(m_jobs.front()));
            const auto task = std::exchange(m_task, {});
            jobsLocker.unlock();

            // another program can have kept it from being opened after a repair
            if (!db.isOpen() && !db.open())
            {
                LogMsg(DBResumeDataStorage::tr("Couldn't open the resume data database. File: \"%1\". Error: %2")
                        .arg(m_path.toString(), db.lastError().text()), Log::WARNING);
            }

            bool isSaved = db.isOpen() || unsavedJobs.empty();
            while (isSaved && !unsavedJobs.empty())
                isSaved = performJobs(db, unsavedJobs, std::ssize(unsavedJobs));
            m_isSavingDelayed = !isSaved;

            if (task && !isLastAttempt)
                task(db);
        }

        db.close();
    }

    QSqlDatabase::removeDatabase(m_connectionName);
}

void DBResumeDataStorage::Worker::requestInterruption()
{
    const QMutexLocker jobsLocker {&m_jobsMutex};
    QThread::requestInterruption();
    m_waitCondition.wakeAll();
}

bool BitTorrent::DBResumeDataStorage::Worker::isSavingDelayed() const
{
    return m_isSavingDelayed;
}

void BitTorrent::DBResumeDataStorage::Worker::store(const TorrentID &id, LoadTorrentParams resumeData)
{
    addJob(std::make_unique<StoreJob>(id, std::move(resumeData)));
}

void BitTorrent::DBResumeDataStorage::Worker::remove(const TorrentID &id)
{
    addJob(std::make_unique<RemoveJob>(id));
}

void BitTorrent::DBResumeDataStorage::Worker::storeQueue(const QList<TorrentID> &queue)
{
    addJob(std::make_unique<StoreQueueJob>(queue));
}

void BitTorrent::DBResumeDataStorage::Worker::finishImport()
{
    addJob(std::make_unique<FinishImportJob>());
}

void BitTorrent::DBResumeDataStorage::Worker::check()
{
    const QMutexLocker jobsLocker {&m_jobsMutex};
    m_task = [this](QSqlDatabase db) { checkDB(db); };
    m_waitCondition.wakeAll();
}

void BitTorrent::DBResumeDataStorage::Worker::repair()
{
    const QMutexLocker jobsLocker {&m_jobsMutex};
    m_task = [this](QSqlDatabase db) { repairDB(db); };
    m_waitCondition.wakeAll();
}

void BitTorrent::DBResumeDataStorage::Worker::addJob(std::unique_ptr<Job> job)
{
    const QMutexLocker jobsLocker {&m_jobsMutex};
    m_jobs.push(std::move(job));
    m_waitCondition.wakeAll();
}

bool BitTorrent::DBResumeDataStorage::Worker::performJobs(QSqlDatabase db, std::vector<std::unique_ptr<Job>> &jobs, const qsizetype count)
{
    QWriteLocker dbLocker {&m_dbLock};

    // `db.transaction()` wouldn't notice a locked database before the first job
    if (QSqlQuery query {db}; !query.exec(u"BEGIN IMMEDIATE;"_s))
    {
        LogMsg(DBResumeDataStorage::tr("Save resume data transaction failed. Error: %1").arg(query.lastError().text()), Log::WARNING);
        return false;
    }

    qsizetype performedJobsCount = 0;
    QSqlError jobError;
    while (!jobError.isValid() && (performedJobsCount < count))
    {
        jobError = jobs[performedJobsCount]->perform(db);
        ++performedJobsCount;
    }

    const bool isDamaged = isDamageError(jobError);
    if (isDamaged || !db.commit())
    {
        LogMsg(DBResumeDataStorage::tr("Save resume data transaction failed. Error: %1")
                .arg((isDamaged ? jobError : db.lastError()).text()), Log::WARNING);
        db.rollback();

        // The page stays damaged, so the job that needs it must not hold up the others
        if (!isDamaged)
            return false;

        m_unsavedTorrents.insert(jobs[performedJobsCount - 1]->torrentID());
        emit static_cast<DBResumeDataStorage *>(parent())->damageDetected();
        jobs.erase(jobs.begin() + (performedJobsCount - 1));
        dbLocker.unlock();
        // the jobs before it are saved now, or each such job would repeat them
        return (performedJobsCount == 1) || performJobs(db, jobs, (performedJobsCount - 1));
    }

    qDebug() << "Resume data changes are committed. Transacted jobs:" << performedJobsCount;

    // The previous storage would bring removed torrents back once it is used again,
    // but it has to stay complete until the import is finished
    if (QSqlQuery query {db}; query.exec(u"PRAGMA user_version;"_s) && query.next() && (query.value(0).toInt() == 0))
    {
        const Path importDir = m_path.parentPath() / Path(u"BT_backup"_s);
        for (qsizetype i = 0; i < performedJobsCount; ++i)
            jobs[i]->removeImportedFiles(importDir);
    }

    jobs.erase(jobs.begin(), (jobs.begin() + performedJobsCount));
    return true;
}

void BitTorrent::DBResumeDataStorage::Worker::checkDB(QSqlDatabase db) const
{
    QSqlQuery query {db};
    // pages that this connection still has in memory would hide damage in the file
    query.exec(u"PRAGMA shrink_memory;"_s);
    const bool hasResult = query.exec(u"PRAGMA integrity_check(1);"_s) && query.next();
    QString result = hasResult ? query.value(0).toString() : query.lastError().text();
    // the disk may only have failed for a moment
    if ((result == u"ok") && !m_unsavedTorrents.isEmpty())
        result = DBResumeDataStorage::tr("Some changes couldn't be saved.");
    const bool isDamaged = (result != u"ok");
    if (isDamaged)
        LogMsg(DBResumeDataStorage::tr("The resume data database is damaged. File: \"%1\". Error: %2").arg(m_path.toString(), result), Log::CRITICAL);
    else
        LogMsg(DBResumeDataStorage::tr("No damage was found in the resume data database. File: \"%1\"").arg(m_path.toString()));

    emit static_cast<DBResumeDataStorage *>(parent())->checked(isDamaged);
}

void BitTorrent::DBResumeDataStorage::Worker::repairDB(QSqlDatabase db)
{
    auto *storage = static_cast<DBResumeDataStorage *>(parent());
    const Path newPath = m_path + u".new"_s;
    const Path backupPath = m_path + u".%1.bak"_s.arg(QDateTime::currentDateTime().toString(u"yyyyMMdd-hhmmss"_s));

    const QWriteLocker dbLocker {&m_dbLock};

    try
    {
        // what is only in the write-ahead log would not be in the backup
        if (QSqlQuery query {db}; !query.exec(u"PRAGMA wal_checkpoint(TRUNCATE);"_s))
            throw RuntimeError(query.lastError().text());

        const QSet<TorrentID> savedTorrents = copyTorrents(db, newPath);

        db.close();
        // a write-ahead log that another program keeps open would be taken for the one of the new database
        const bool isInUse = (m_path + u"-wal"_s).exists();
        if (!isInUse && Utils::Fs::renameFile(m_path, backupPath))
        {
            // Another program, for example a virus scanner, can have a file open for a moment,
            // and without a file of this name the program would go on with an empty database
            while (!Utils::Fs::renameFile(newPath, m_path) && !Utils::Fs::renameFile(backupPath, m_path) && !isInterruptionRequested())
                QThread::sleep(1s);
        }
        if (m_path.exists())
            db.open();
        if (newPath.exists())
            throw RuntimeError(DBResumeDataStorage::tr("The file can't be replaced. Another program may be using it."));

        m_unsavedTorrents.clear();
        LogMsg(DBResumeDataStorage::tr("The resume data database is repaired. The damaged one is kept as a backup. File: \"%1\"").arg(backupPath.toString()));
        emit storage->repaired(savedTorrents);
    }
    catch (const RuntimeError &err)
    {
        // without a database, the next start takes the new one
        if (m_path.exists())
            removeDB(newPath);

        LogMsg(DBResumeDataStorage::tr("Couldn't repair the resume data database. File: \"%1\". Error: %2").arg(m_path.toString(), err.message()), Log::CRITICAL);
        emit storage->repairFailed();
    }
}

QSet<TorrentID> BitTorrent::DBResumeDataStorage::Worker::copyTorrents(QSqlDatabase db, const Path &newPath) const
{
    const QString connectionName = u"ResumeDataStorageRepair"_s;
    const auto connectionGuard = qScopeGuard([&connectionName] { QSqlDatabase::removeDatabase(connectionName); });

    // an interrupted repair can have left it
    if (const auto result = Utils::Fs::removeFile(newPath); !result)
        throw RuntimeError(result.error());

    auto newDB = QSqlDatabase::addDatabase(u"QSQLITE"_s, connectionName);
    newDB.setDatabaseName(newPath.data());
    if (!newDB.open())
        throw RuntimeError(newDB.lastError().text());

    static_cast<DBResumeDataStorage *>(parent())->createDB(newDB);

    QList<Column> columns;
    const QSqlRecord record = newDB.record(DB_TABLE_TORRENTS);
    for (int i = 0; i < record.count(); ++i)
    {
        if (const QString name = record.fieldName(i); name != DB_COLUMN_ID.name)
            columns.append(makeColumn(name));
    }

    QSqlQuery reader {db};
    reader.setForwardOnly(true);
    const QList<TorrentRow> rows = findRows(reader);
    reader.prepare(u"SELECT * FROM %1 WHERE %2 = %3;"_s
            .arg(quoted(DB_TABLE_TORRENTS), quoted(DB_COLUMN_ID.name), DB_COLUMN_ID.placeholder));

    if (!newDB.transaction())
        throw RuntimeError(newDB.lastError().text());

    QSqlQuery writer {newDB};
    if (!writer.prepare(makeInsertStatement(DB_TABLE_TORRENTS, columns)))
        throw RuntimeError(writer.lastError().text());

    QSet<TorrentID> savedTorrents;
    for (const TorrentRow &row : rows)
    {
        if (isInterruptionRequested())
            break;

        // A torrent without a valid ID can't be loaded. The session saves those again whose last change couldn't be saved.
        if (!row.torrentID.isValid() || m_unsavedTorrents.contains(row.torrentID))
            continue;

        reader.bindValue(DB_COLUMN_ID.placeholder, row.number);
        if (!reader.exec() || !reader.next())
            continue;

        for (const Column &column : asConst(columns))
            writer.bindValue(column.placeholder, reader.value(column.name));

        if (writer.exec())
            savedTorrents.insert(row.torrentID);
        else if ((writer.lastError().nativeErrorCode().toInt() & 0xFF) != DB_ERROR_CONSTRAINT)
            throw RuntimeError(writer.lastError().text());
    }

    if (isInterruptionRequested())
        throw RuntimeError(DBResumeDataStorage::tr("Canceled."));

    // there is nothing to import
    if (!writer.exec(u"PRAGMA user_version = 0;"_s))
        throw RuntimeError(writer.lastError().text());

    if (!newDB.commit())
        throw RuntimeError(newDB.lastError().text());

    // the file gets its new name without a write-ahead log
    if (!writer.exec(u"PRAGMA wal_checkpoint(TRUNCATE);"_s))
        throw RuntimeError(writer.lastError().text());

    return savedTorrents;
}

namespace
{
    using namespace BitTorrent;

    StoreJob::StoreJob(const TorrentID &torrentID, LoadTorrentParams resumeData)
        : m_torrentID {torrentID}
        , m_resumeData {std::move(resumeData)}
    {
    }

    QSqlError StoreJob::perform(QSqlDatabase db)
    {
        // We need to adjust native libtorrent resume data
        lt::add_torrent_params p = m_resumeData.ltAddTorrentParams;
        p.save_path = Profile::instance()->toPortablePath(Path(p.save_path))
                .toString().toStdString();
        if (m_resumeData.stopped)
        {
            p.flags |= lt::torrent_flags::paused;
            p.flags &= ~lt::torrent_flags::auto_managed;
        }
        else
        {
            // Torrent can be actually "running" but temporarily "paused" to perform some
            // service jobs behind the scenes so we need to restore it as "running"
            if (m_resumeData.operatingMode == BitTorrent::TorrentOperatingMode::AutoManaged)
            {
                p.flags |= lt::torrent_flags::auto_managed;
            }
            else
            {
                p.flags &= ~lt::torrent_flags::paused;
                p.flags &= ~lt::torrent_flags::auto_managed;
            }
        }

        QList<Column> columns {
            DB_COLUMN_TORRENT_ID,
            DB_COLUMN_NAME,
            DB_COLUMN_CATEGORY,
            DB_COLUMN_TAGS,
            DB_COLUMN_COMMENT,
            DB_COLUMN_TARGET_SAVE_PATH,
            DB_COLUMN_DOWNLOAD_PATH,
            DB_COLUMN_CONTENT_LAYOUT,
            DB_COLUMN_RATIO_LIMIT,
            DB_COLUMN_SEEDING_TIME_LIMIT,
            DB_COLUMN_INACTIVE_SEEDING_TIME_LIMIT,
            DB_COLUMN_SHARE_LIMITS_MODE,
            DB_COLUMN_SHARE_LIMIT_ACTION,
            DB_COLUMN_HAS_OUTER_PIECES_PRIORITY,
            DB_COLUMN_HAS_SEED_STATUS,
            DB_COLUMN_OPERATING_MODE,
            DB_COLUMN_STOPPED,
            DB_COLUMN_STOP_CONDITION,
            DB_COLUMN_SSL_CERTIFICATE,
            DB_COLUMN_SSL_PRIVATE_KEY,
            DB_COLUMN_SSL_DH_PARAMS,
            DB_COLUMN_RESUMEDATA
        };

        lt::entry data = lt::write_resume_data(p);

        // metadata is stored in separate column
        QByteArray bencodedMetadata;
        if (p.ti)
        {
            lt::entry::dictionary_type &dataDict = data.dict();
            lt::entry metadata {lt::entry::dictionary_t};
            lt::entry::dictionary_type &metadataDict = metadata.dict();
            metadataDict.insert(dataDict.extract("info"));
            metadataDict.insert(dataDict.extract("creation date"));
            metadataDict.insert(dataDict.extract("created by"));
            metadataDict.insert(dataDict.extract("comment"));

            try
            {
                bencodedMetadata.reserve(512 * 1024);
                lt::bencode(std::back_inserter(bencodedMetadata), metadata);
            }
            catch (const std::exception &err)
            {
                LogMsg(ResumeDataStorage::tr("Couldn't save torrent metadata. Error: %1.")
#if LIBTORRENT_VERSION_NUM >= 20100
                        .arg(QString::fromStdString(err.what())), Log::CRITICAL);
#else
                        .arg(QString::fromLocal8Bit(err.what())), Log::CRITICAL);
#endif
                return {};
            }

            columns.append(DB_COLUMN_METADATA);
        }

        QByteArray bencodedResumeData;
        bencodedResumeData.reserve(256 * 1024);
        lt::bencode(std::back_inserter(bencodedResumeData), data);

        const QString insertTorrentStatement = makeInsertStatement(DB_TABLE_TORRENTS, columns)
                + makeOnConflictUpdateStatement(DB_COLUMN_TORRENT_ID, columns);
        QSqlQuery query {db};

        try
        {
            if (!query.prepare(insertTorrentStatement))
                throw RuntimeError(query.lastError().text());

            query.bindValue(DB_COLUMN_TORRENT_ID.placeholder, m_torrentID.toString());
            query.bindValue(DB_COLUMN_NAME.placeholder, m_resumeData.name);
            query.bindValue(DB_COLUMN_CATEGORY.placeholder, m_resumeData.category);
            query.bindValue(DB_COLUMN_TAGS.placeholder, (m_resumeData.tags.isEmpty()
                    ? QString() : Utils::String::joinIntoString(m_resumeData.tags, u","_s)));
            query.bindValue(DB_COLUMN_COMMENT.placeholder, m_resumeData.comment);
            query.bindValue(DB_COLUMN_CONTENT_LAYOUT.placeholder, Utils::String::fromEnum(m_resumeData.contentLayout));
            query.bindValue(DB_COLUMN_RATIO_LIMIT.placeholder, static_cast<int>(m_resumeData.shareLimits.ratioLimit * 1000));
            query.bindValue(DB_COLUMN_SEEDING_TIME_LIMIT.placeholder, m_resumeData.shareLimits.seedingTimeLimit);
            query.bindValue(DB_COLUMN_INACTIVE_SEEDING_TIME_LIMIT.placeholder, m_resumeData.shareLimits.inactiveSeedingTimeLimit);
            query.bindValue(DB_COLUMN_SHARE_LIMITS_MODE.placeholder, Utils::String::fromEnum(m_resumeData.shareLimits.mode));
            query.bindValue(DB_COLUMN_SHARE_LIMIT_ACTION.placeholder, Utils::String::fromEnum(m_resumeData.shareLimits.action));
            query.bindValue(DB_COLUMN_HAS_OUTER_PIECES_PRIORITY.placeholder, m_resumeData.firstLastPiecePriority);
            query.bindValue(DB_COLUMN_HAS_SEED_STATUS.placeholder, m_resumeData.hasFinishedStatus);
            query.bindValue(DB_COLUMN_OPERATING_MODE.placeholder, Utils::String::fromEnum(m_resumeData.operatingMode));
            query.bindValue(DB_COLUMN_STOPPED.placeholder, m_resumeData.stopped);
            query.bindValue(DB_COLUMN_STOP_CONDITION.placeholder, Utils::String::fromEnum(m_resumeData.stopCondition));
            query.bindValue(DB_COLUMN_SSL_CERTIFICATE.placeholder, QString::fromLatin1(m_resumeData.sslParameters.certificate.toPem()));
            query.bindValue(DB_COLUMN_SSL_PRIVATE_KEY.placeholder, QString::fromLatin1(m_resumeData.sslParameters.privateKey.toPem()));
            query.bindValue(DB_COLUMN_SSL_DH_PARAMS.placeholder, QString::fromLatin1(m_resumeData.sslParameters.dhParams));

            if (!m_resumeData.useAutoTMM)
            {
                query.bindValue(DB_COLUMN_TARGET_SAVE_PATH.placeholder, Profile::instance()->toPortablePath(m_resumeData.savePath).data());
                query.bindValue(DB_COLUMN_DOWNLOAD_PATH.placeholder, Profile::instance()->toPortablePath(m_resumeData.downloadPath).data());
            }

            query.bindValue(DB_COLUMN_RESUMEDATA.placeholder, bencodedResumeData);
            if (!bencodedMetadata.isEmpty())
                query.bindValue(DB_COLUMN_METADATA.placeholder, bencodedMetadata);

            if (!query.exec())
                throw RuntimeError(query.lastError().text());
        }
        catch (const RuntimeError &err)
        {
            LogMsg(ResumeDataStorage::tr("Couldn't store resume data for torrent '%1'. Error: %2")
                    .arg(m_torrentID.toString(), err.message()), Log::CRITICAL);
        }

        return query.lastError();
    }

    TorrentID StoreJob::torrentID() const
    {
        return m_torrentID;
    }

    RemoveJob::RemoveJob(const TorrentID &torrentID)
        : m_torrentID {torrentID}
    {
    }

    QSqlError RemoveJob::perform(QSqlDatabase db)
    {
        const auto deleteTorrentStatement = u"DELETE FROM %1 WHERE %2 = %3;"_s
                .arg(quoted(DB_TABLE_TORRENTS), quoted(DB_COLUMN_TORRENT_ID.name), DB_COLUMN_TORRENT_ID.placeholder);

        QSqlQuery query {db};
        try
        {
            if (!query.prepare(deleteTorrentStatement))
                throw RuntimeError(query.lastError().text());

            query.bindValue(DB_COLUMN_TORRENT_ID.placeholder, m_torrentID.toString());

            if (!query.exec())
                throw RuntimeError(query.lastError().text());
        }
        catch (const RuntimeError &err)
        {
            LogMsg(ResumeDataStorage::tr("Couldn't delete resume data of torrent '%1'. Error: %2")
                    .arg(m_torrentID.toString(), err.message()), Log::CRITICAL);
        }

        return query.lastError();
    }

    void RemoveJob::removeImportedFiles(const Path &importDir) const
    {
        const Path resumeFilename {u"%1.fastresume"_s.arg(m_torrentID.toString())};
        std::ignore = Utils::Fs::removeFile(importDir / resumeFilename);

        const Path torrentFilename {u"%1.torrent"_s.arg(m_torrentID.toString())};
        std::ignore = Utils::Fs::removeFile(importDir / torrentFilename);
    }

    TorrentID RemoveJob::torrentID() const
    {
        return m_torrentID;
    }

    StoreQueueJob::StoreQueueJob(const QList<TorrentID> &queue)
        : m_queue {queue}
    {
    }

    QSqlError StoreQueueJob::perform(QSqlDatabase db)
    {
        const auto updateQueuePosStatement = u"UPDATE %1 SET %2 = %3 WHERE %4 = %5;"_s
                .arg(quoted(DB_TABLE_TORRENTS), quoted(DB_COLUMN_QUEUE_POSITION.name), DB_COLUMN_QUEUE_POSITION.placeholder
                        , quoted(DB_COLUMN_TORRENT_ID.name), DB_COLUMN_TORRENT_ID.placeholder);

        QSqlQuery query {db};
        try
        {
            if (!query.prepare(updateQueuePosStatement))
                throw RuntimeError(query.lastError().text());

            int pos = 0;
            for (const TorrentID &torrentID : m_queue)
            {
                query.bindValue(DB_COLUMN_TORRENT_ID.placeholder, torrentID.toString());
                query.bindValue(DB_COLUMN_QUEUE_POSITION.placeholder, pos++);
                if (!query.exec())
                    throw RuntimeError(query.lastError().text());
            }
        }
        catch (const RuntimeError &err)
        {
            LogMsg(ResumeDataStorage::tr("Couldn't store torrents queue positions. Error: %1")
                    .arg(err.message()), Log::CRITICAL);
        }

        return query.lastError();
    }

    QSqlError FinishImportJob::perform(QSqlDatabase db)
    {
        QSqlQuery query {db};
        query.exec(u"PRAGMA user_version = 0;"_s);
        return query.lastError();
    }
}
