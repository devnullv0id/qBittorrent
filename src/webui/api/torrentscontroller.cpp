/*
 * Bittorrent Client using Qt and libtorrent.
 * Copyright (C) 2018-2026  Vladimir Golovnev <glassez@yandex.ru>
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

#include "torrentscontroller.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <concepts>
#include <iterator>
#include <limits>
#include <list>

#include <QBitArray>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFuture>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>

#include "base/addtorrentmanager.h"
#include "base/bittorrent/categoryoptions.h"
#include "base/bittorrent/downloadpriority.h"
#include "base/bittorrent/infohash.h"
#include "base/bittorrent/peeraddress.h"
#include "base/bittorrent/peerinfo.h"
#include "base/bittorrent/session.h"
#include "base/bittorrent/sslparameters.h"
#include "base/bittorrent/torrent.h"
#include "base/bittorrent/torrentdescriptor.h"
#include "base/bittorrent/trackerentry.h"
#include "base/bittorrent/trackerentrystatus.h"
#include "base/interfaces/iapplication.h"
#include "base/global.h"
#include "base/logger.h"
#include "base/net/downloadmanager.h"
#include "base/preferences.h"
#include "base/search/searchdownloadhandler.h"
#include "base/search/searchpluginmanager.h"
#include "base/torrentfilter.h"
#include "base/utils/compare.h"
#include "base/utils/datetime.h"
#include "base/utils/dict.h"
#include "base/utils/fs.h"
#include "base/utils/io.h"
#include "base/utils/sslkey.h"
#include "base/utils/string.h"
#include "apierror.h"
#include "apistatus.h"
#include "serialize/serialize_torrent.h"

// Tracker keys
const QString KEY_TRACKER_URL = u"url"_s;
const QString KEY_TRACKER_NAME = u"name"_s;
const QString KEY_TRACKER_UPDATING = u"updating"_s;
const QString KEY_TRACKER_STATUS = u"status"_s;
const QString KEY_TRACKER_DISABLED_FOR_TORRENT = u"disabled_for_torrent"_s;
const QString KEY_TRACKER_TIER = u"tier"_s;
const QString KEY_TRACKER_MSG = u"msg"_s;
const QString KEY_TRACKER_BT_VERSION = u"bt_version"_s;
const QString KEY_TRACKER_PEERS_COUNT = u"num_peers"_s;
const QString KEY_TRACKER_SEEDS_COUNT = u"num_seeds"_s;
const QString KEY_TRACKER_LEECHES_COUNT = u"num_leeches"_s;
const QString KEY_TRACKER_DOWNLOADED_COUNT = u"num_downloaded"_s;
const QString KEY_TRACKER_NEXT_ANNOUNCE = u"next_announce"_s;
const QString KEY_TRACKER_MIN_ANNOUNCE = u"min_announce"_s;
const QString KEY_TRACKER_ENDPOINTS = u"endpoints"_s;

// Web seed keys
const QString KEY_WEBSEED_URL = u"url"_s;

// Torrent keys (Properties)
const QString KEY_PROP_TIME_ELAPSED = u"time_elapsed"_s;
const QString KEY_PROP_SEEDING_TIME = u"seeding_time"_s;
const QString KEY_PROP_ETA = u"eta"_s;
const QString KEY_PROP_CONNECT_COUNT = u"nb_connections"_s;
const QString KEY_PROP_CONNECT_COUNT_LIMIT = u"nb_connections_limit"_s;
const QString KEY_PROP_DOWNLOADED = u"total_downloaded"_s;
const QString KEY_PROP_DOWNLOADED_SESSION = u"total_downloaded_session"_s;
const QString KEY_PROP_UPLOADED = u"total_uploaded"_s;
const QString KEY_PROP_UPLOADED_SESSION = u"total_uploaded_session"_s;
const QString KEY_PROP_DL_SPEED = u"dl_speed"_s;
const QString KEY_PROP_DL_SPEED_AVG = u"dl_speed_avg"_s;
const QString KEY_PROP_UP_SPEED = u"up_speed"_s;
const QString KEY_PROP_UP_SPEED_AVG = u"up_speed_avg"_s;
const QString KEY_PROP_DL_LIMIT = u"dl_limit"_s;
const QString KEY_PROP_UP_LIMIT = u"up_limit"_s;
const QString KEY_PROP_WASTED = u"total_wasted"_s;
const QString KEY_PROP_SEEDS = u"seeds"_s;
const QString KEY_PROP_SEEDS_TOTAL = u"seeds_total"_s;
const QString KEY_PROP_PEERS = u"peers"_s;
const QString KEY_PROP_PEERS_TOTAL = u"peers_total"_s;
const QString KEY_PROP_RATIO = u"share_ratio"_s;
const QString KEY_PROP_POPULARITY = u"popularity"_s;
const QString KEY_PROP_REANNOUNCE = u"reannounce"_s;
const QString KEY_PROP_TOTAL_SIZE = u"total_size"_s;
const QString KEY_PROP_PIECES_NUM = u"pieces_num"_s;
const QString KEY_PROP_PIECE_SIZE = u"piece_size"_s;
const QString KEY_PROP_PIECES_HAVE = u"pieces_have"_s;
const QString KEY_PROP_CREATED_BY = u"created_by"_s;
const QString KEY_PROP_LAST_SEEN = u"last_seen"_s;
const QString KEY_PROP_ADDITION_DATE = u"addition_date"_s;
const QString KEY_PROP_COMPLETION_DATE = u"completion_date"_s;
const QString KEY_PROP_CREATION_DATE = u"creation_date"_s;
const QString KEY_PROP_SAVE_PATH = u"save_path"_s;
const QString KEY_PROP_DOWNLOAD_PATH = u"download_path"_s;
const QString KEY_PROP_COMMENT = u"comment"_s;
const QString KEY_PROP_IS_PRIVATE = u"is_private"_s; // deprecated, "private" should be used instead
const QString KEY_PROP_PRIVATE = u"private"_s;
const QString KEY_PROP_SSL_CERTIFICATE = u"ssl_certificate"_s;
const QString KEY_PROP_SSL_PRIVATEKEY = u"ssl_private_key"_s;
const QString KEY_PROP_SSL_DHPARAMS = u"ssl_dh_params"_s;
const QString KEY_PROP_HAS_METADATA = u"has_metadata"_s;
const QString KEY_PROP_PROGRESS = u"progress"_s;
const QString KEY_PROP_FILES = u"files"_s;
const QString KEY_PROP_TRACKERS = u"trackers"_s;


// File keys
const QString KEY_FILE_INDEX = u"index"_s;
const QString KEY_FILE_NAME = u"name"_s;
const QString KEY_FILE_SIZE = u"size"_s;
const QString KEY_FILE_PROGRESS = u"progress"_s;
const QString KEY_FILE_PRIORITY = u"priority"_s;
const QString KEY_FILE_IS_SEED = u"is_seed"_s;
const QString KEY_FILE_PIECE_RANGE = u"piece_range"_s;
const QString KEY_FILE_AVAILABILITY = u"availability"_s;

// Torrent info
const QString KEY_TORRENTINFO_FILE_LENGTH = u"length"_s;
const QString KEY_TORRENTINFO_FILE_PATH = u"path"_s;
const QString KEY_TORRENTINFO_FILES = u"files"_s;
const QString KEY_TORRENTINFO_INFO = u"info"_s;
const QString KEY_TORRENTINFO_LENGTH = u"length"_s;
const QString KEY_TORRENTINFO_PIECE_LENGTH = u"piece_length"_s;
const QString KEY_TORRENTINFO_TRACKERS = u"trackers"_s;
const QString KEY_TORRENTINFO_WEBSEEDS = u"webseeds"_s;

// Parameter names
const QString PARAM_CATEGORY = u"category"_s;
const QString PARAM_SAVE_PATH = u"savePath"_s;
const QString PARAM_DOWNLOAD_PATH = u"downloadPath"_s;
const QString PARAM_DOWNLOAD_PATH_ENABLED = u"downloadPathEnabled"_s;

namespace
{
    using Utils::String::parseBool;
    using Utils::String::parseInt;
    using Utils::String::parseDouble;

    const QSet<QString> SUPPORTED_WEB_SEED_SCHEMES {u"http"_s, u"https"_s, u"ftp"_s};

    template <typename Func>
    void applyToTorrents(const QStringList &idList, Func func)
        requires std::invocable<Func, BitTorrent::Torrent *>
    {
        if ((idList.size() == 1) && (idList[0] == u"all"))
        {
            for (BitTorrent::Torrent *const torrent : asConst(BitTorrent::Session::instance()->torrents()))
                func(torrent);
        }
        else
        {
            for (const QString &idString : idList)
            {
                const auto hash = BitTorrent::TorrentID::fromString(idString);
                BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->getTorrent(hash);
                if (torrent)
                    func(torrent);
            }
        }
    }

    std::optional<Tag> getOptionalTag(const StringMap &params, const QString &name)
    {
        const std::optional<QString> optionalValue = Utils::Dict::get(params, name);
        if (optionalValue)
            return Tag(*optionalValue);

        return std::nullopt;
    }

    void applyShareLimitsParams(BitTorrent::ShareLimits &shareLimits, const StringMap &params)
    {
        const QString PARAM_RATIO_LIMIT = u"ratioLimit"_s;
        const QString PARAM_SEEDING_TIME_LIMIT = u"seedingTimeLimit"_s;
        const QString PARAM_INACTIVE_SEEDING_TIME_LIMIT = u"inactiveSeedingTimeLimit"_s;
        const QString PARAM_SHARE_LIMITS_MODE = u"shareLimitsMode"_s;
        const QString PARAM_SHARE_LIMIT_ACTION = u"shareLimitAction"_s;

        if (const std::optional<QString> value = Utils::Dict::get(params, PARAM_RATIO_LIMIT))
        {
            const std::optional<double> ratioLimit = parseDouble(*value);
            if (!ratioLimit || !std::isfinite(*ratioLimit)
                    || ((*ratioLimit < 0)
                        && (*ratioLimit != BitTorrent::DEFAULT_RATIO_LIMIT)
                        && (*ratioLimit != BitTorrent::NO_RATIO_LIMIT)))
                throw APIError(APIErrorType::BadParams, TorrentsController::tr("'%1' parameter has invalid value").arg(PARAM_RATIO_LIMIT));

            shareLimits.ratioLimit = *ratioLimit;
        }

        if (const std::optional<QString> value = Utils::Dict::get(params, PARAM_SEEDING_TIME_LIMIT))
        {
            const std::optional<int> seedingTimeLimit = parseInt(*value);
            if (!seedingTimeLimit || (*seedingTimeLimit < BitTorrent::DEFAULT_SEEDING_TIME_LIMIT))
                throw APIError(APIErrorType::BadParams, TorrentsController::tr("'%1' parameter has invalid value").arg(PARAM_SEEDING_TIME_LIMIT));

            shareLimits.seedingTimeLimit = *seedingTimeLimit;
        }

        if (const std::optional<QString> value = Utils::Dict::get(params, PARAM_INACTIVE_SEEDING_TIME_LIMIT))
        {
            const std::optional<int> inactiveSeedingTimeLimit = parseInt(*value);
            if (!inactiveSeedingTimeLimit || (*inactiveSeedingTimeLimit < BitTorrent::DEFAULT_SEEDING_TIME_LIMIT))
                throw APIError(APIErrorType::BadParams, TorrentsController::tr("'%1' parameter has invalid value").arg(PARAM_INACTIVE_SEEDING_TIME_LIMIT));

            shareLimits.inactiveSeedingTimeLimit = *inactiveSeedingTimeLimit;
        }

        // an unrecognized value must not silently fall back to `Default`, which would reset
        // a setting that the caller did not intend to change
        if (const std::optional<QString> value = Utils::Dict::get(params, PARAM_SHARE_LIMITS_MODE))
        {
            const auto mode = Utils::String::toEnum(*value, BitTorrent::ShareLimitsMode::Default);
            if (Utils::String::fromEnum(mode) != *value)
                throw APIError(APIErrorType::BadParams, TorrentsController::tr("'%1' parameter has invalid value").arg(PARAM_SHARE_LIMITS_MODE));

            shareLimits.mode = mode;
        }

        if (const std::optional<QString> value = Utils::Dict::get(params, PARAM_SHARE_LIMIT_ACTION))
        {
            const auto action = Utils::String::toEnum(*value, BitTorrent::ShareLimitAction::Default);
            if (Utils::String::fromEnum(action) != *value)
                throw APIError(APIErrorType::BadParams, TorrentsController::tr("'%1' parameter has invalid value").arg(PARAM_SHARE_LIMIT_ACTION));

            shareLimits.action = action;
        }
    }

    QJsonArray getStickyTrackers(const BitTorrent::Torrent *const torrent)
    {
        int seedsDHT = 0, seedsPeX = 0, seedsLSD = 0, leechesDHT = 0, leechesPeX = 0, leechesLSD = 0;
        const QList<BitTorrent::PeerInfo> peersList = torrent->fetchPeerInfo().takeResult();
        for (const BitTorrent::PeerInfo &peer : peersList)
        {
            if (peer.isConnecting())
                continue;

            if (peer.isSeed())
            {
                if (peer.fromDHT())
                    ++seedsDHT;
                if (peer.fromPeX())
                    ++seedsPeX;
                if (peer.fromLSD())
                    ++seedsLSD;
            }
            else
            {
                if (peer.fromDHT())
                    ++leechesDHT;
                if (peer.fromPeX())
                    ++leechesPeX;
                if (peer.fromLSD())
                    ++leechesLSD;
            }
        }

        const int working = static_cast<int>(BitTorrent::TrackerEndpointState::Working);
        const int disabled = 0;

        const QString privateMsg {QCoreApplication::translate("TrackerListWidget", "This torrent is private")};
        const bool isTorrentPrivate = torrent->isPrivate();
        const bool dhtEnabled = torrent->session()->isDHTEnabled();
        const bool pexEnabled = torrent->session()->isPeXEnabled();
        const bool lsdEnabled = torrent->session()->isLSDEnabled();
        const bool dhtDisabledForTorrent = isTorrentPrivate || torrent->isDHTDisabled();
        const bool pexDisabledForTorrent = isTorrentPrivate || torrent->isPEXDisabled();
        const bool lsdDisabledForTorrent = isTorrentPrivate || torrent->isLSDDisabled();

        const QJsonObject dht
        {
            {KEY_TRACKER_URL, u"** [DHT] **"_s},
            {KEY_TRACKER_TIER, -1},
            {KEY_TRACKER_MSG, (isTorrentPrivate ? privateMsg : u""_s)},
            {KEY_TRACKER_STATUS, ((dhtEnabled && !dhtDisabledForTorrent) ? working : disabled)},
            {KEY_TRACKER_DISABLED_FOR_TORRENT, (dhtEnabled && dhtDisabledForTorrent)},
            {KEY_TRACKER_PEERS_COUNT, 0},
            {KEY_TRACKER_DOWNLOADED_COUNT, 0},
            {KEY_TRACKER_SEEDS_COUNT, seedsDHT},
            {KEY_TRACKER_LEECHES_COUNT, leechesDHT}
        };

        const QJsonObject pex
        {
            {KEY_TRACKER_URL, u"** [PeX] **"_s},
            {KEY_TRACKER_TIER, -1},
            {KEY_TRACKER_MSG, (isTorrentPrivate ? privateMsg : u""_s)},
            {KEY_TRACKER_STATUS, ((pexEnabled && !pexDisabledForTorrent) ? working : disabled)},
            {KEY_TRACKER_DISABLED_FOR_TORRENT, (pexEnabled && pexDisabledForTorrent)},
            {KEY_TRACKER_PEERS_COUNT, 0},
            {KEY_TRACKER_DOWNLOADED_COUNT, 0},
            {KEY_TRACKER_SEEDS_COUNT, seedsPeX},
            {KEY_TRACKER_LEECHES_COUNT, leechesPeX}
        };

        const QJsonObject lsd
        {
            {KEY_TRACKER_URL, u"** [LSD] **"_s},
            {KEY_TRACKER_TIER, -1},
            {KEY_TRACKER_MSG, (isTorrentPrivate ? privateMsg : u""_s)},
            {KEY_TRACKER_STATUS, ((lsdEnabled && !lsdDisabledForTorrent) ? working : disabled)},
            {KEY_TRACKER_DISABLED_FOR_TORRENT, (lsdEnabled && lsdDisabledForTorrent)},
            {KEY_TRACKER_PEERS_COUNT, 0},
            {KEY_TRACKER_DOWNLOADED_COUNT, 0},
            {KEY_TRACKER_SEEDS_COUNT, seedsLSD},
            {KEY_TRACKER_LEECHES_COUNT, leechesLSD}
        };

        return {dht, pex, lsd};
    }

    QJsonArray getTrackers(const BitTorrent::Torrent *const torrent)
    {
        const auto now = std::chrono::system_clock::now();
        const auto timepointNow = BitTorrent::AnnounceTimePoint::clock::now();
        const auto toSecondsSinceEpoch = [&now, &timepointNow](const BitTorrent::AnnounceTimePoint &time) -> qint64
        {
            const auto timeEpoch = (now + (time - timepointNow)).time_since_epoch();
            return std::chrono::duration_cast<std::chrono::seconds>(timeEpoch).count();
        };

        QJsonArray trackerList;

        for (const BitTorrent::TrackerEntryStatus &tracker : asConst(torrent->trackers()))
        {
            QJsonArray endpointsList;

            for (const BitTorrent::TrackerEndpointStatus &endpoint : tracker.endpoints)
            {
                endpointsList << QJsonObject
                {
                    {KEY_TRACKER_NAME, endpoint.name},
                    {KEY_TRACKER_UPDATING, endpoint.isUpdating},
                    {KEY_TRACKER_STATUS, static_cast<int>(endpoint.state)},
                    {KEY_TRACKER_MSG, endpoint.message},
                    {KEY_TRACKER_BT_VERSION, static_cast<int>(endpoint.btVersion)},
                    {KEY_TRACKER_PEERS_COUNT, endpoint.numPeers},
                    {KEY_TRACKER_SEEDS_COUNT, endpoint.numSeeds},
                    {KEY_TRACKER_LEECHES_COUNT, endpoint.numLeeches},
                    {KEY_TRACKER_DOWNLOADED_COUNT, endpoint.numDownloaded},
                    {KEY_TRACKER_NEXT_ANNOUNCE, toSecondsSinceEpoch(endpoint.nextAnnounceTime)},
                    {KEY_TRACKER_MIN_ANNOUNCE, toSecondsSinceEpoch(endpoint.minAnnounceTime)}
                };
            }

            trackerList << QJsonObject
            {
                {KEY_TRACKER_URL, tracker.url},
                {KEY_TRACKER_TIER, tracker.tier},
                {KEY_TRACKER_UPDATING, tracker.isUpdating},
                {KEY_TRACKER_STATUS, static_cast<int>(tracker.state)},
                {KEY_TRACKER_MSG, tracker.message},
                {KEY_TRACKER_PEERS_COUNT, tracker.numPeers},
                {KEY_TRACKER_SEEDS_COUNT, tracker.numSeeds},
                {KEY_TRACKER_LEECHES_COUNT, tracker.numLeeches},
                {KEY_TRACKER_DOWNLOADED_COUNT, tracker.numDownloaded},
                {KEY_TRACKER_NEXT_ANNOUNCE, toSecondsSinceEpoch(tracker.nextAnnounceTime)},
                {KEY_TRACKER_MIN_ANNOUNCE, toSecondsSinceEpoch(tracker.minAnnounceTime)},
                {KEY_TRACKER_ENDPOINTS, endpointsList}
            };
        }

        return trackerList;
    }

    QJsonArray getFiles(const BitTorrent::Torrent *const torrent, QList<int> fileIndexes = {})
    {
        Q_ASSERT(torrent->hasMetadata());
        if (!torrent->hasMetadata()) [[unlikely]]
            return {};

        if (fileIndexes.isEmpty())
        {
            const int filesCount = torrent->filesCount();
            fileIndexes.reserve(filesCount);
            for (int i = 0; i < filesCount; ++i)
                fileIndexes.append(i);
        }

        QJsonArray fileList;
        const QList<BitTorrent::DownloadPriority> priorities = torrent->filePriorities();
        const QList<qreal> fp = torrent->filesProgress();
        const QList<qreal> fileAvailability = torrent->fetchAvailableFileFractions().takeResult();
        const BitTorrent::TorrentInfo info = torrent->info();
        for (const int index : asConst(fileIndexes))
        {
            const BitTorrent::TorrentInfo::PieceRange idx = info.filePieces(index);

            const QJsonObject fileDict =
            {
                {KEY_FILE_INDEX, index},
                {KEY_FILE_PROGRESS, fp[index]},
                {KEY_FILE_PRIORITY, static_cast<int>(priorities[index])},
                {KEY_FILE_SIZE, torrent->fileSize(index)},
                {KEY_FILE_AVAILABILITY, fileAvailability[index]},
                // need to provide paths using a platform-independent separator format
                {KEY_FILE_NAME, torrent->filePath(index).data()},
                {KEY_FILE_PIECE_RANGE, QJsonArray {idx.first(), idx.last()}}
            };

            fileList.append(fileDict);
        }

        return fileList;
    }

    QList<BitTorrent::TorrentID> toTorrentIDs(const QStringList &idStrings)
    {
        QList<BitTorrent::TorrentID> idList;
        idList.reserve(idStrings.size());
        for (const QString &hash : idStrings)
            idList << BitTorrent::TorrentID::fromString(hash);
        return idList;
    }

    nonstd::expected<QUrl, QString> validateWebSeedUrl(const QString &urlStr)
    {
        const QString normalizedUrlStr = QUrl::fromPercentEncoding(urlStr.toLatin1());

        const QUrl url {normalizedUrlStr, QUrl::StrictMode};
        if (!url.isValid())
            return nonstd::unexpected(TorrentsController::tr("\"%1\" is not a valid URL").arg(normalizedUrlStr));

        if (!SUPPORTED_WEB_SEED_SCHEMES.contains(url.scheme()))
            return nonstd::unexpected(TorrentsController::tr("URL scheme must be one of [%1]").arg(SUPPORTED_WEB_SEED_SCHEMES.values().join(u", ")));

        return url;
    }

    QJsonObject serializeInfoHash(const BitTorrent::InfoHash &infoHash)
    {
        return {
            {KEY_TORRENT_INFOHASHV1, infoHash.v1().toString()},
            {KEY_TORRENT_INFOHASHV2, infoHash.v2().toString()},
            {KEY_TORRENT_ID, infoHash.toTorrentID().toString()},
        };
    }

    QJsonObject serializeTorrentInfo(const BitTorrent::TorrentInfo &info)
    {
        qlonglong torrentSize = 0;
        QJsonArray files;

        QList<BitTorrent::DownloadPriority> filePriorities;
        BitTorrent::Session::instance()->applyFilenameFilter(info.filePaths(), filePriorities);

        for (int fileIndex = 0; fileIndex < info.filesCount(); ++fileIndex)
        {
            const qlonglong fileSize = info.fileSize(fileIndex);
            torrentSize += fileSize;
            QJsonObject file
            {
                // use platform-independent separators
                {KEY_TORRENTINFO_FILE_PATH, info.filePath(fileIndex).data()},
                {KEY_TORRENTINFO_FILE_LENGTH, fileSize}
            };

            if (!filePriorities.isEmpty())
                file.insert(KEY_FILE_PRIORITY, static_cast<int>(filePriorities.at(fileIndex)));

            files << file;
        }

        const BitTorrent::InfoHash infoHash = info.infoHash();

        return {
            {KEY_TORRENT_INFOHASHV1, infoHash.v1().toString()},
            {KEY_TORRENT_INFOHASHV2, infoHash.v2().toString()},
            {KEY_TORRENT_ID, infoHash.toTorrentID().toString()},
            {KEY_TORRENTINFO_INFO, QJsonObject {
                {KEY_TORRENTINFO_FILES, files},
                {KEY_TORRENTINFO_LENGTH, torrentSize},
                {KEY_TORRENT_NAME, info.name()},
                {KEY_TORRENTINFO_PIECE_LENGTH, info.pieceLength()},
                {KEY_PROP_PIECES_NUM, info.piecesCount()},
                {KEY_PROP_PRIVATE, info.isPrivate()},
            }},
        };
    }

    QJsonObject serializeTorrentInfo(const BitTorrent::TorrentDescriptor &torrentDescr)
    {
        QJsonObject info = serializeTorrentInfo(torrentDescr.info().value());

        QJsonArray trackers;
        for (const BitTorrent::TrackerEntry &tracker : asConst(torrentDescr.trackers()))
        {
            trackers << QJsonObject
            {
                {KEY_TRACKER_URL, tracker.url},
                {KEY_TRACKER_TIER, tracker.tier}
            };
        }
        info.insert(KEY_TORRENTINFO_TRACKERS, trackers);

        QJsonArray webseeds;
        for (const QUrl &webseed : asConst(torrentDescr.urlSeeds()))
        {
            webseeds << webseed.toString();
        }
        info.insert(KEY_TORRENTINFO_WEBSEEDS, webseeds);

        info.insert(KEY_PROP_CREATED_BY, torrentDescr.creator());
        info.insert(KEY_PROP_CREATION_DATE, Utils::DateTime::toSecsSinceEpoch(torrentDescr.creationDate()));
        info.insert(KEY_PROP_COMMENT, torrentDescr.comment());

        return info;
    }

    QJsonObject serializeTorrentInfo(const BitTorrent::Torrent &torrent)
    {
        QJsonObject info = serializeTorrentInfo(torrent.info());

        QJsonArray trackers;
        for (const BitTorrent::TrackerEntryStatus &tracker : asConst(torrent.trackers()))
        {
            trackers << QJsonObject
            {
                {KEY_TRACKER_URL, tracker.url},
                {KEY_TRACKER_TIER, tracker.tier}
            };
        }
        info.insert(KEY_TORRENTINFO_TRACKERS, trackers);

        QJsonArray webseeds;
        for (const QUrl &webseed : asConst(torrent.urlSeeds()))
        {
            webseeds << webseed.toString();
        }
        info.insert(KEY_TORRENTINFO_WEBSEEDS, webseeds);

        info.insert(KEY_PROP_CREATED_BY, torrent.creator());
        info.insert(KEY_PROP_CREATION_DATE, Utils::DateTime::toSecsSinceEpoch(torrent.creationDate()));
        info.insert(KEY_PROP_COMMENT, torrent.comment());

        return info;
    }

    nonstd::expected<BitTorrent::DownloadPriority, QString> parseDownloadPriority(const QString &priorityStr)
    {
        bool ok = false;
        const auto priority = static_cast<BitTorrent::DownloadPriority>(priorityStr.toInt(&ok));
        if (!ok)
            return nonstd::unexpected(TorrentsController::tr("Priority must be an integer"));
        if (!isValidDownloadPriority(priority))
            return nonstd::unexpected(TorrentsController::tr("Priority is not valid"));
        return priority;
    }

    TorrentFilter::Status parseTorrentStatus(const QString &statusStr)
    {
        if (statusStr == u"downloading")
            return TorrentFilter::Downloading;

        if (statusStr == u"seeding")
            return TorrentFilter::Seeding;

        if (statusStr == u"completed")
            return TorrentFilter::Completed;

        if (statusStr == u"stopped")
            return TorrentFilter::Stopped;

        if (statusStr == u"running")
            return TorrentFilter::Running;

        if (statusStr == u"active")
            return TorrentFilter::Active;

        if (statusStr == u"inactive")
            return TorrentFilter::Inactive;

        if (statusStr == u"stalled")
            return TorrentFilter::Stalled;

        if (statusStr == u"stalled_uploading")
            return TorrentFilter::StalledUploading;

        if (statusStr == u"stalled_downloading")
            return TorrentFilter::StalledDownloading;

        if (statusStr == u"checking")
            return TorrentFilter::Checking;

        if (statusStr == u"moving")
            return TorrentFilter::Moving;

        if (statusStr == u"errored")
            return TorrentFilter::Errored;

        return TorrentFilter::All;
    }
}

TorrentsController::TorrentsController(IApplication *app, QObject *parent)
    : APIController(app, parent)
{
    connect(BitTorrent::Session::instance(), &BitTorrent::Session::metadataDownloaded, this, &TorrentsController::onMetadataDownloaded);
}

void TorrentsController::countAction()
{
    setResult(QString::number(BitTorrent::Session::instance()->torrentsCount()));
}

// Returns all the torrents in JSON format.
// The return value is a JSON-formatted list of dictionaries.
// The dictionary keys are:
//   - "hash": Torrent hash (ID)
//   - "name": Torrent name
//   - "size": Torrent size
//   - "progress": Torrent progress
//   - "dlspeed": Torrent download speed
//   - "upspeed": Torrent upload speed
//   - "priority": Torrent queue position (-1 if queuing is disabled)
//   - "num_seeds": Torrent seeds connected to
//   - "num_complete": Torrent seeds in the swarm
//   - "num_leechs": Torrent leechers connected to
//   - "num_incomplete": Torrent leechers in the swarm
//   - "ratio": Torrent share ratio
//   - "eta": Torrent ETA
//   - "state": Torrent state
//   - "error": Torrent error message (empty if the torrent is not in error state)
//   - "seq_dl": Torrent sequential download state
//   - "f_l_piece_prio": Torrent first last piece priority state
//   - "force_start": Torrent force start state
//   - "category": Torrent category
// GET params:
//   - filter (string): all, downloading, seeding, completed, stopped, running, active, inactive, stalled, stalled_uploading, stalled_downloading
//   - category (string): torrent category for filtering by it (empty string means "uncategorized"; no "category" param presented means "any category")
//   - tag (string): torrent tag for filtering by it (empty string means "untagged"; no "tag" param presented means "any tag")
//   - hashes (string): filter by hashes, can contain multiple hashes separated by |
//   - private (bool): filter torrents that are from private trackers (true) or not (false). Empty means any torrent (no filtering)
//   - fields (string): include only these keys and the one given as "sort", can contain multiple keys separated by |. Empty means all keys
//   - includeFiles (bool): include files in list output (true) or not (false). Empty means not included
//   - includeTrackers (bool): include trackers in list output (true) or not (false). Empty means not included
//   - sort (string): name of column for sorting by its value
//   - reverse (bool): enable reverse sorting
//   - limit (int): set limit number of torrents returned (if greater than 0, otherwise - unlimited)
//   - offset (int): set offset (if less than 0 - offset from end)
void TorrentsController::infoAction()
{
    const QString filter {params()[u"filter"_s]};
    const std::optional<QString> category = Utils::Dict::get(params(), u"category"_s);
    const std::optional<Tag> tag = getOptionalTag(params(), u"tag"_s);
    const QString sortedColumn {params()[u"sort"_s]};
    const bool reverse {parseBool(params()[u"reverse"_s]).value_or(false)};
    int limit {params()[u"limit"_s].toInt()};
    int offset {params()[u"offset"_s].toInt()};
    const QStringList hashes {params()[u"hashes"_s].split(u'|', Qt::SkipEmptyParts)};
    const std::optional<bool> isPrivate = parseBool(params()[u"private"_s]);
    const QStringList fieldList {params()[u"fields"_s].split(u'|', Qt::SkipEmptyParts)};
    const QSet<QString> fields {fieldList.cbegin(), fieldList.cend()};
    const bool includeFiles = parseBool(params()[u"includeFiles"_s]).value_or(false);
    const bool includeTrackers = parseBool(params()[u"includeTrackers"_s]).value_or(false);

    const BitTorrent::Session *session = BitTorrent::Session::instance();
    QList<BitTorrent::Torrent *> torrents;
    if (hashes.isEmpty())
    {
        torrents = session->torrents();
    }
    else
    {
        TorrentIDSet ids;
        for (const QString &hash : hashes)
            ids.insert(BitTorrent::TorrentID::fromString(hash));
        for (const BitTorrent::TorrentID &id : asConst(ids))
        {
            if (BitTorrent::Torrent *torrent = session->getTorrent(id))
                torrents.append(torrent);
        }
    }

    const TorrentFilter torrentFilter {parseTorrentStatus(filter), TorrentFilter::AnyID, category, tag, isPrivate};
    QVariantList torrentList;
    for (const BitTorrent::Torrent *torrent : asConst(torrents))
    {
        if (!torrentFilter.match(torrent))
            continue;

        QVariantMap serializedTorrent = serialize(*torrent, fields);
        if (serializedTorrent.size() < fields.size())
            throw APIError(APIErrorType::BadParams, tr("'%1' parameter has invalid value").arg(u"fields"_s));

        if (!fields.isEmpty() && !sortedColumn.isEmpty())
            serializedTorrent.insert(serialize(*torrent, {sortedColumn}));
        if (includeFiles && torrent->hasMetadata())
            serializedTorrent.insert(KEY_PROP_FILES, getFiles(torrent));
        if (includeTrackers)
            serializedTorrent.insert(KEY_PROP_TRACKERS, getTrackers(torrent));

        torrentList.append(serializedTorrent);
    }

    if (torrentList.isEmpty())
    {
        setResult(QJsonArray {});
        return;
    }

    if (!sortedColumn.isEmpty())
    {
        if (!torrentList[0].toMap().contains(sortedColumn))
            throw APIError(APIErrorType::BadParams, tr("'sort' parameter is invalid"));

        const auto lessThan = [](const QVariant &left, const QVariant &right) -> bool
        {
            Q_ASSERT(left.userType() == right.userType());

            switch (left.userType())
            {
            case QMetaType::Bool:
                return left.value<bool>() < right.value<bool>();
            case QMetaType::Double:
                return left.value<double>() < right.value<double>();
            case QMetaType::Float:
                return left.value<float>() < right.value<float>();
            case QMetaType::Int:
                return left.value<int>() < right.value<int>();
            case QMetaType::LongLong:
                return left.value<qlonglong>() < right.value<qlonglong>();
            case QMetaType::QString:
                return left.value<QString>() < right.value<QString>();
            default:
                qWarning("Unhandled QVariant comparison, type: %d, name: %s"
                        , left.userType(), left.metaType().name());
                break;
            }
            return false;
        };

        std::ranges::sort(torrentList
            , [reverse, &sortedColumn, &lessThan](const QVariant &torrent1, const QVariant &torrent2)
        {
            const QVariant value1 {torrent1.toMap().value(sortedColumn)};
            const QVariant value2 {torrent2.toMap().value(sortedColumn)};
            return reverse ? lessThan(value2, value1) : lessThan(value1, value2);
        });
    }

    const qsizetype size = torrentList.size();
    // normalize offset
    if (offset < 0)
        offset = size + offset;
    // normalize limit
    if (limit <= 0)
        limit = -1; // unlimited

    if ((limit > 0) || (offset > 0))
        torrentList = torrentList.mid(offset, limit);

    setResult(QJsonArray::fromVariantList(torrentList));
}

namespace
{
    using TextComparator = int (*)(const QString &left, const QString &right);

    // QCollatorSortKey isn't used: on Windows, it orders differently
    template <Qt::CaseSensitivity caseSensitivity>
    int compareTexts(const QString &left, const QString &right)
    {
        static const Utils::Compare::NaturalCompare<caseSensitivity> naturalCompare {};
        return naturalCompare(left, right);
    }

    TextComparator textComparator(const QString &column)
    {
        return ((column == u"name") || (column == u"category") || (column == u"tags"))
            ? compareTexts<Qt::CaseInsensitive> : compareTexts<Qt::CaseSensitive>;
    }

    QString cachedTrackerHost(const QString &url)
    {
        static QHash<QString, QString> hosts;
        auto it = hosts.constFind(url);
        if (it == hosts.cend())
            it = hosts.insert(url, getTrackerHost(url));
        return it.value();
    }

    const QStringList windowStatuses {u"all"_s, u"downloading"_s, u"seeding"_s, u"completed"_s, u"running"_s, u"stopped"_s
        , u"active"_s, u"inactive"_s, u"stalled"_s, u"stalled_uploading"_s, u"stalled_downloading"_s, u"checking"_s
        , u"moving"_s, u"errored"_s};

    // the status filters read only the state, whether the torrent transfers, is stopped or errored: one group each
    int statusGroup(const BitTorrent::Torrent *torrent)
    {
        return (static_cast<int>(torrent->state()) * 8) + (torrent->isActive() ? 4 : 0)
            + (torrent->isStopped() ? 2 : 0) + (torrent->isErrored() ? 1 : 0);
    }

    QStringList matchingStatuses(const BitTorrent::Torrent *torrent)
    {
        QStringList statuses;
        for (const QString &status : windowStatuses)
        {
            if (TorrentFilter(parseTorrentStatus(status)).match(torrent))
                statuses.append(status);
        }
        return statuses;
    }

    bool belongsToCategory(const QString &torrentCategory, const QString &category)
    {
        if (category.size() < torrentCategory.size())
            return (torrentCategory.at(category.size()) == u'/') && torrentCategory.startsWith(category);
        return (torrentCategory == category);
    }

    QStringList trackerHosts(const BitTorrent::Torrent *torrent)
    {
        QStringList hosts;
        for (const BitTorrent::TrackerEntryStatus &trackerStatus : asConst(torrent->trackers()))
        {
            const QString host = cachedTrackerHost(trackerStatus.url);
            if (!hosts.contains(host))
                hosts.append(host);
        }
        return hosts;
    }

    // torrents/window's counts over all torrents, kept up to date from the session's signals
    class WindowCounts final : public QObject
    {
    public:
        static WindowCounts *instance()
        {
            WindowCounts *counts = made();
            counts->countWaiting(counts->m_waiting.size());
            return counts;
        }

        static void prepare(void (*done)())
        {
            made()->countSome(done);
        }

        quint64 statusGeneration() const
        {
            return m_statusGeneration;
        }

        // the sidebar's filters (status, category, tag, tracker host or announce status) for passes(). It reads what
        // the counts keep of each torrent and not the torrent itself, whose memory may not be in RAM because of the
        // RAM usage limit
        struct SidebarFilter
        {
            const TorrentFilter *torrentFilter = nullptr;
            QSet<int> groups;
            std::optional<QString> category;
            std::optional<QString> tag;
            std::optional<QString> tracker;
            std::optional<BitTorrent::TorrentAnnounceStatus> announce;
        };

        SidebarFilter sidebarFilter(const TorrentFilter &torrentFilter, const QString &status, const std::optional<QString> &category
            , const std::optional<Tag> &tag, const std::optional<QString> &tracker
            , const std::optional<BitTorrent::TorrentAnnounceStatus> &announce) const
        {
            SidebarFilter sidebar {.torrentFilter = &torrentFilter, .groups = {}, .category = category
                , .tag = (tag ? std::optional<QString>(tag->toString()) : std::nullopt), .tracker = tracker, .announce = announce};
            const bool allStatuses = !windowStatuses.contains(status);
            for (auto it = m_groups.cbegin(); it != m_groups.cend(); ++it)
            {
                if (allStatuses || it->statuses.contains(status))
                    sidebar.groups.insert(it.key());
            }
            return sidebar;
        }

        QString lowerName(const BitTorrent::Torrent *torrent) const
        {
            const auto it = m_parts.constFind(torrent);
            return (it != m_parts.cend()) ? it->name : torrent->name().toLower();
        }

        BitTorrent::TorrentID::UnderlyingType id(const BitTorrent::Torrent *torrent) const
        {
            const auto it = m_parts.constFind(torrent);
            return (it != m_parts.cend()) ? it->id : BitTorrent::TorrentID::UnderlyingType(torrent->id());
        }

        static bool holds(const QString &column)
        {
            return (column == u"name") || (column == u"category") || (column == u"tags") || (column == u"added_on")
                || (column == u"creation_date") || (column == u"total_size");
        }

        qint64 addedOn(const BitTorrent::Torrent *torrent) const
        {
            const auto it = m_parts.constFind(torrent);
            return (it != m_parts.cend()) ? it->addedOn : Utils::DateTime::toSecsSinceEpoch(torrent->addedTime());
        }

        qint64 createdOn(const BitTorrent::Torrent *torrent) const
        {
            const auto it = m_parts.constFind(torrent);
            return (it != m_parts.cend()) ? it->createdOn : Utils::DateTime::toSecsSinceEpoch(torrent->creationDate());
        }

        qint64 totalSize(const BitTorrent::Torrent *torrent) const
        {
            const auto it = m_parts.constFind(torrent);
            return (it != m_parts.cend()) ? it->totalSize : torrent->totalSize();
        }

        QString category(const BitTorrent::Torrent *torrent) const
        {
            const auto it = m_parts.constFind(torrent);
            return (it != m_parts.cend()) ? it->category : torrent->category();
        }

        QString tags(const BitTorrent::Torrent *torrent) const
        {
            const auto it = m_parts.constFind(torrent);
            return (it != m_parts.cend()) ? it->tags.join(u", "_s) : Utils::String::joinIntoString(torrent->tags(), u", "_s);
        }

        bool passes(const BitTorrent::Torrent *torrent, const SidebarFilter &sidebar) const
        {
            const auto it = m_parts.constFind(torrent);
            // not counted, or a tracker's host with an announce status (each tracker's own state; not asked by the WebUI)
            if ((it == m_parts.cend()) || (sidebar.tracker && sidebar.announce))
                return sidebar.torrentFilter->match(torrent);
            const Part &part = *it;
            if (!sidebar.groups.contains(part.group))
                return false;
            if (sidebar.category && !belongsToCategory(part.category, *sidebar.category))
                return false;
            if (sidebar.tag && (sidebar.tag->isEmpty() ? !part.tags.isEmpty() : !part.tags.contains(*sidebar.tag)))
                return false;
            if (sidebar.tracker)
                return sidebar.tracker->isEmpty() ? part.hosts.isEmpty() : part.hosts.contains(*sidebar.tracker);
            if (sidebar.announce)
                return *sidebar.announce ? part.announce.testAnyFlags(*sidebar.announce) : !part.announce;
            return true;
        }

        QJsonObject toJson() const
        {
            QJsonObject statusObject;
            for (const QString &statusName : windowStatuses)
            {
                qlonglong count = 0;
                for (const StatusGroup &group : asConst(m_groups))
                {
                    if (group.statuses.contains(statusName))
                        count += group.torrents.size();
                }
                statusObject[statusName] = count;
            }
            const auto toObject = [](const QHash<QString, qlonglong> &counts) -> QJsonObject
            {
                QJsonObject object;
                for (auto it = counts.cbegin(); it != counts.cend(); ++it)
                {
                    if (it.value() > 0)
                        object[it.key()] = it.value();
                }
                return object;
            };
            return {
                {u"status"_s, statusObject},
                {u"categories"_s, toObject(m_categories)},
                {u"tags"_s, toObject(m_tags)},
                {u"trackers"_s, toObject(m_trackers)},
                {u"tracker_error"_s, m_trackerErrors},
                {u"other_error"_s, m_otherErrors},
                {u"warning"_s, m_warnings}
            };
        }

    private:
        struct Part
        {
            int group = 0;
            QString category;
            QStringList tags;
            QStringList hosts;
            BitTorrent::TorrentAnnounceStatus announce;
            QString name;
            BitTorrent::TorrentID::UnderlyingType id;
            qint64 addedOn = 0;
            qint64 createdOn = 0;
            qint64 totalSize = 0;
        };

        struct StatusGroup
        {
            QStringList statuses;
            QSet<const BitTorrent::Torrent *> torrents;
        };

        static WindowCounts *made()
        {
            static WindowCounts *counts = new WindowCounts(BitTorrent::Session::instance());
            return counts;
        }

        explicit WindowCounts(BitTorrent::Session *session)
            : QObject(session)
        {
            for (const BitTorrent::Torrent *torrent : asConst(session->torrents()))
                m_waiting.insert(torrent);
            m_parts.reserve(m_waiting.size());
            // torrents added, and those restored at startup, which come only this way
            connect(session, &BitTorrent::Session::torrentsLoaded, this, [this](const QList<BitTorrent::Torrent *> &torrents)
            {
                for (const BitTorrent::Torrent *torrent : torrents)
                    add(torrent);
            });
            connect(session, &BitTorrent::Session::torrentAboutToBeRemoved, this, [this](BitTorrent::Torrent *torrent)
            {
                m_waiting.remove(torrent);
                remove(torrent);
            });
            connect(session, &BitTorrent::Session::torrentsUpdated, this, [this](const QList<BitTorrent::Torrent *> &torrents)
            {
                for (const BitTorrent::Torrent *torrent : torrents)
                    moveGroup(torrent);
            });
            connect(session, &BitTorrent::Session::torrentStopped, this, [this](BitTorrent::Torrent *torrent) { moveGroup(torrent); });
            connect(session, &BitTorrent::Session::torrentStarted, this, [this](BitTorrent::Torrent *torrent) { moveGroup(torrent); });
            const auto again = [this](BitTorrent::Torrent *torrent)
            {
                const auto before = m_parts.constFind(torrent);
                const bool known = (before != m_parts.cend());
                const int group = known ? before->group : 0;
                const BitTorrent::TorrentAnnounceStatus announce = known ? before->announce : BitTorrent::TorrentAnnounceStatus();
                remove(torrent);
                add(torrent);
                const Part &now = *m_parts.constFind(torrent);
                if (!known || (now.group != group) || (now.announce != announce))
                    ++m_statusGeneration;
            };
            connect(session, &BitTorrent::Session::torrentCategoryChanged, this, again);
            connect(session, &BitTorrent::Session::torrentTagAdded, this, again);
            connect(session, &BitTorrent::Session::torrentTagRemoved, this, again);
            connect(session, &BitTorrent::Session::trackersAdded, this, again);
            connect(session, &BitTorrent::Session::trackersRemoved, this, again);
            connect(session, &BitTorrent::Session::trackersReset, this, again);
            connect(session, &BitTorrent::Session::trackerEntryStatusesUpdated, this, again);
            const auto renamed = [this](BitTorrent::Torrent *torrent)
            {
                if (const auto it = m_parts.find(torrent); it != m_parts.end())
                    it->name = torrent->name().toLower();
            };
            connect(session, &BitTorrent::Session::torrentNameChanged, this, renamed);
            connect(session, &BitTorrent::Session::torrentMetadataReceived, this, [this](BitTorrent::Torrent *torrent)
            {
                if (const auto it = m_parts.find(torrent); it != m_parts.end())
                {
                    it->name = torrent->name().toLower();
                    it->createdOn = Utils::DateTime::toSecsSinceEpoch(torrent->creationDate());
                    it->totalSize = torrent->totalSize();
                }
            });
            connect(session, &BitTorrent::Session::torrentInfoHashChanged, this, [this](BitTorrent::Torrent *torrent)
            {
                if (const auto it = m_parts.find(torrent); it != m_parts.end())
                    it->id = torrent->id();
            });
        }

        void add(const BitTorrent::Torrent *torrent)
        {
            if (m_parts.contains(torrent))
                return;
            Part part {.group = statusGroup(torrent), .category = shared(torrent->category()), .tags = {}, .hosts = {}
                , .announce = torrent->announceStatus(), .name = torrent->name().toLower(), .id = torrent->id()
                , .addedOn = Utils::DateTime::toSecsSinceEpoch(torrent->addedTime())
                , .createdOn = Utils::DateTime::toSecsSinceEpoch(torrent->creationDate()), .totalSize = torrent->totalSize()};
            for (const Tag &tag : asConst(torrent->tags()))
                part.tags.append(shared(tag.toString()));
            for (const QString &host : asConst(trackerHosts(torrent)))
                part.hosts.append(shared(host));
            addToGroup(part.group, torrent);
            apply(part, 1);
            m_parts.insert(torrent, part);
        }

        void remove(const BitTorrent::Torrent *torrent)
        {
            const auto it = m_parts.constFind(torrent);
            if (it == m_parts.cend())
                return;
            m_groups[it->group].torrents.remove(torrent);
            apply(*it, -1);
            m_parts.erase(it);
        }

        void moveGroup(const BitTorrent::Torrent *torrent)
        {
            const auto it = m_parts.find(torrent);
            if (it == m_parts.end())
                return;
            if (const int group = statusGroup(torrent); group != it->group)
            {
                m_groups[it->group].torrents.remove(torrent);
                addToGroup(group, torrent);
                it->group = group;
                ++m_statusGeneration;
            }
        }

        void addToGroup(const int key, const BitTorrent::Torrent *torrent)
        {
            StatusGroup &group = m_groups[key];
            // matched while the torrent is in this state: it can change before the session reports it
            if (group.torrents.isEmpty())
                group.statuses = matchingStatuses(torrent);
            group.torrents.insert(torrent);
        }

        QString shared(const QString &name)
        {
            return *m_names.insert(name);
        }

        void apply(const Part &part, const int sign)
        {
            m_categories[part.category] += sign;
            if (part.tags.isEmpty())
                m_tags[QString()] += sign;
            for (const QString &tag : part.tags)
                m_tags[tag] += sign;
            if (part.hosts.isEmpty())
                m_trackers[QString()] += sign;
            for (const QString &host : part.hosts)
                m_trackers[host] += sign;
            m_trackerErrors += sign * part.announce.testFlag(BitTorrent::TorrentAnnounceStatusFlag::HasTrackerError);
            m_otherErrors += sign * part.announce.testFlag(BitTorrent::TorrentAnnounceStatusFlag::HasOtherError);
            m_warnings += sign * part.announce.testFlag(BitTorrent::TorrentAnnounceStatusFlag::HasWarning);
        }

        void countWaiting(qsizetype count, const qint64 limit = -1)
        {
            QElapsedTimer timer;
            timer.start();
            for (auto it = m_waiting.begin(); (it != m_waiting.end()) && (count > 0)
                && ((limit < 0) || (timer.elapsed() < limit)); --count)
            {
                add(*it);
                it = m_waiting.erase(it);
            }
        }

        void countSome(void (*done)())
        {
            countWaiting(m_waiting.size(), 20);
            if (m_waiting.isEmpty())
                done();
            else
                QTimer::singleShot(0, this, [this, done] { countSome(done); });
        }

        QSet<const BitTorrent::Torrent *> m_waiting;
        QHash<const BitTorrent::Torrent *, Part> m_parts;
        QSet<QString> m_names;
        QHash<int, StatusGroup> m_groups;
        QHash<QString, qlonglong> m_categories;
        QHash<QString, qlonglong> m_tags;
        QHash<QString, qlonglong> m_trackers;
        qlonglong m_trackerErrors = 0;
        qlonglong m_otherErrors = 0;
        qlonglong m_warnings = 0;
        quint64 m_statusGeneration = 0;
    };

    // the order the WebUI gives the states (client.js)
    int statusOrder(const BitTorrent::TorrentState state)
    {
        using enum BitTorrent::TorrentState;
        switch (state)
        {
        case ForcedDownloading: return 0;
        case Downloading: return 1;
        case ForcedDownloadingMetadata: return 2;
        case DownloadingMetadata: return 3;
        case StalledDownloading: return 4;
        case ForcedUploading: return 5;
        case Uploading: return 6;
        case StalledUploading: return 7;
        case CheckingResumeData: return 8;
        case QueuedDownloading: return 9;
        case QueuedUploading: return 10;
        case CheckingUploading: return 11;
        case CheckingDownloading: return 12;
        case StoppedDownloading: return 13;
        case StoppedUploading: return 14;
        case Moving: return 15;
        case MissingFiles: return 16;
        case Error: return 17;
        default: return -1;
        }
    }

    struct WindowItem
    {
        const BitTorrent::Torrent *torrent = nullptr;
        double number = 0;
        double number2 = 0;  // the second key of "num_seeds" and "num_leechs"
        QString text {};
        // the ID's digest itself, which decides between equal values: a TorrentID keeps its digest in a separate block
        // of memory, so comparing two would have to read two such blocks
        BitTorrent::TorrentID::UnderlyingType id {};
    };

    void setSortKey(WindowItem &item, const QString &column, const WindowCounts *counts)
    {
        const BitTorrent::Torrent &t = *item.torrent;
        const auto secs = [](const QDateTime &time) -> double { return static_cast<double>(Utils::DateTime::toSecsSinceEpoch(time)); };
        if (column == u"name")
            item.text = counts->lowerName(&t);
        else if (column == u"category")
            item.text = counts->category(&t);
        else if (column == u"tags")
            item.text = counts->tags(&t);
        else if (column == u"tracker")
            item.text = t.currentTracker();
        else if (column == u"save_path")
            item.text = t.savePath().toString();
        else if (column == u"download_path")
            item.text = t.downloadPath().toString();
        else if (column == u"infohash_v1")
            item.text = t.infoHash().v1().toString();
        else if (column == u"infohash_v2")
            item.text = t.infoHash().v2().toString();
        else if ((column == u"priority") || column.isEmpty())
            item.number = (t.queuePosition() < 0) ? std::numeric_limits<double>::infinity() : (t.queuePosition() + 1);
        else if ((column == u"status") || (column == u"state"))
            item.number = statusOrder(t.state());
        else if (column == u"size")
            item.number = t.wantedSize();
        else if (column == u"total_size")
            item.number = counts->totalSize(&t);
        else if (column == u"progress")
            item.number = t.progress();
        else if (column == u"num_seeds")
            std::tie(item.number, item.number2) = std::pair<double, double>(t.totalSeedsCount(), t.seedsCount());
        else if (column == u"num_leechs")
            std::tie(item.number, item.number2) = std::pair<double, double>(t.totalLeechersCount(), t.leechsCount());
        else if (column == u"dlspeed")
            item.number = t.downloadPayloadRate();
        else if (column == u"upspeed")
            item.number = t.uploadPayloadRate();
        else if (column == u"eta")
            item.number = t.eta();
        else if (column == u"ratio")
            item.number = (t.realRatio() >= BitTorrent::Torrent::MAX_RATIO) ? -1 : t.realRatio();
        else if (column == u"popularity")
            item.number = t.popularity();
        else if (column == u"added_on")
            item.number = counts->addedOn(&t);
        else if (column == u"completion_on")
            item.number = secs(t.completedTime());
        else if (column == u"creation_date")
            item.number = counts->createdOn(&t);
        else if (column == u"seen_complete")
            item.number = secs(t.lastSeenComplete());
        else if (column == u"dl_limit")
            item.number = t.downloadLimit();
        else if (column == u"up_limit")
            item.number = t.uploadLimit();
        else if (column == u"downloaded")
            item.number = t.totalDownload();
        else if (column == u"uploaded")
            item.number = t.totalUpload();
        else if (column == u"downloaded_session")
            item.number = t.totalPayloadDownload();
        else if (column == u"uploaded_session")
            item.number = t.totalPayloadUpload();
        else if (column == u"amount_left")
            item.number = t.remainingSize();
        else if (column == u"completed")
            item.number = t.completedSize();
        else if (column == u"time_active")
            item.number = t.activeTime();
        else if (column == u"availability")
            item.number = t.distributedCopies();
        else if (column == u"reannounce")
            item.number = t.nextAnnounce();
        else
        {
            const QVariantMap values = serialize(t);
            const auto value = values.constFind((column == u"state_icon") ? u"state"_s : column);
            if (value == values.cend())
                throw APIError(APIErrorType::BadParams, TorrentsController::tr("'%1' parameter has invalid value").arg(u"sort"_s));
            if (value->typeId() == QMetaType::QString)
                item.text = value->toString();
            else
                item.number = value->toDouble();
            // a share limit can be NaN, which would break the sorting
            if (std::isnan(item.number))
                item.number = 0;
        }
    }

    // only the columns that the counts keep need the counts, and getting them counts every torrent still waiting at once
    const WindowCounts *countsFor(const QString &column)
    {
        return WindowCounts::holds(column) ? WindowCounts::instance() : nullptr;
    }

    WindowItem windowItem(const BitTorrent::Torrent *torrent, const QString &column, const WindowCounts *counts)
    {
        WindowItem item {.torrent = torrent
            , .id = (counts ? counts->id(torrent) : BitTorrent::TorrentID::UnderlyingType(torrent->id()))};
        setSortKey(item, column, counts);
        return item;
    }

    TextComparator windowTextComparator(const QString &column, const std::vector<WindowItem> &items)
    {
        static const QSet<QString> textColumns {u"name"_s, u"category"_s, u"tags"_s, u"tracker"_s, u"save_path"_s
            , u"download_path"_s, u"infohash_v1"_s, u"infohash_v2"_s, u"state_icon"_s};
        const bool texts = textColumns.contains(column)
            || std::ranges::any_of(items, [](const WindowItem &item) { return !item.text.isEmpty(); });
        return texts ? textComparator(column) : nullptr;
    }

    int windowCompare(const WindowItem &left, const WindowItem &right, const TextComparator comparator)
    {
        if (comparator != nullptr)
            return comparator(left.text, right.text);
        if (left.number != right.number)
            return (left.number < right.number) ? -1 : 1;
        if (left.number2 != right.number2)
            return (left.number2 < right.number2) ? -1 : 1;
        return 0;
    }

    bool windowLess(const WindowItem &left, const WindowItem &right, const bool reverse, const TextComparator comparator)
    {
        if (const int result = windowCompare(left, right, comparator); result != 0)
            return reverse ? (result > 0) : (result < 0);
        // ties keep one order whichever way the list is sorted
        return left.id < right.id;
    }

    void sortWindowItems(std::vector<WindowItem> &items, const bool reverse, const TextComparator comparator)
    {
        const auto sortedByComparator = [&items, reverse, comparator]() -> void
        {
            std::ranges::sort(items, [reverse, comparator](const WindowItem &left, const WindowItem &right)
            {
                return windowLess(left, right, reverse, comparator);
            });
        };
        if (!comparator)
            return sortedByComparator();

        const qsizetype most = static_cast<qsizetype>(items.size()) / 2;
        QHash<QString, qsizetype> ranks;
        for (const WindowItem &item : items)
        {
            ranks.insert(item.text, 0);
            if (ranks.size() > most)  // more than half as many values as items, as for names: nothing to gain
                return sortedByComparator();
        }
        QStringList values = ranks.keys();
        std::ranges::sort(values, [comparator](const QString &left, const QString &right)
        {
            return comparator(left, right) < 0;
        });
        qsizetype rank = 0;
        for (qsizetype i = 0; i < values.size(); ++i)
        {
            if ((i > 0) && (comparator(values[i - 1], values[i]) != 0))
                ++rank;
            ranks[values[i]] = rank;
        }
        std::vector<qsizetype> itemRanks;
        std::vector<qsizetype> places;
        itemRanks.reserve(items.size());
        places.reserve(items.size());
        for (const WindowItem &item : items)
        {
            places.push_back(static_cast<qsizetype>(itemRanks.size()));
            itemRanks.push_back(ranks.value(item.text));
        }
        std::ranges::sort(places, [&items, &itemRanks, reverse](const qsizetype left, const qsizetype right)
        {
            if (itemRanks[left] != itemRanks[right])
                return reverse ? (itemRanks[left] > itemRanks[right]) : (itemRanks[left] < itemRanks[right]);
            return items[left].id < items[right].id;
        });
        std::vector<WindowItem> sorted;
        sorted.reserve(items.size());
        for (const qsizetype place : places)
            sorted.push_back(std::move(items[place]));
        items = std::move(sorted);
    }

    // a merge sort that can stop between portions, so that other work comes in between; it sorts the items' places
    class PortionSort
    {
    public:
        PortionSort(const qsizetype count, const bool reverse, const TextComparator comparator)
            : m_reverse {reverse}
            , m_comparator {comparator}
        {
            m_places.reserve(count);
            for (qsizetype place = 0; place < count; ++place)
                m_places.push_back(static_cast<quint32>(place));
        }

        bool sortSome(std::vector<WindowItem> &items, qsizetype comparisons)
        {
            const auto less = [&items, &comparisons, this](const quint32 left, const quint32 right) -> bool
            {
                --comparisons;
                return windowLess(items[left], items[right], m_reverse, m_comparator);
            };
            const auto count = static_cast<qsizetype>(m_places.size());
            while ((comparisons > 0) && (m_width < count))
            {
                if (m_width == 0)
                {
                    const qsizetype end = std::min((m_out + RUN), count);
                    std::ranges::sort((m_places.begin() + m_out), (m_places.begin() + end), less);
                    m_out = end;
                    if (m_out == count)
                    {
                        m_width = RUN;
                        m_out = 0;
                        m_merged.resize(count);
                    }
                    continue;
                }
                if (m_out == m_pairEnd)
                {
                    if (m_out == count)
                    {
                        std::swap(m_places, m_merged);
                        m_width *= 2;
                        m_out = 0;
                        m_pairEnd = 0;
                        continue;
                    }
                    m_left = m_out;
                    m_leftEnd = std::min((m_out + m_width), count);
                    m_right = m_leftEnd;
                    m_pairEnd = std::min((m_leftEnd + m_width), count);
                }
                while ((comparisons > 0) && (m_left < m_leftEnd) && (m_right < m_pairEnd))
                {
                    const bool rightFirst = less(m_places[m_right], m_places[m_left]);
                    m_merged[m_out++] = rightFirst ? m_places[m_right++] : m_places[m_left++];
                }
                if ((m_left == m_leftEnd) || (m_right == m_pairEnd))
                {
                    const auto rest = std::copy((m_places.begin() + m_left), (m_places.begin() + m_leftEnd)
                        , (m_merged.begin() + m_out));
                    std::copy((m_places.begin() + m_right), (m_places.begin() + m_pairEnd), rest);
                    m_left = m_leftEnd;
                    m_right = m_pairEnd;
                    m_out = m_pairEnd;
                }
            }
            if (m_width < count)
                return false;
            putInPlaces(items);
            return true;
        }

    private:
        // a run's sort, about 30,000 comparisons
        static constexpr qsizetype RUN = 2048;

        // the item at the sorted place i is items[m_places[i]]: each cycle of places moved round once
        void putInPlaces(std::vector<WindowItem> &items)
        {
            for (quint32 start = 0; start < m_places.size(); ++start)
            {
                if (m_places[start] == start)
                    continue;
                WindowItem held = std::move(items[start]);
                quint32 place = start;
                while (m_places[place] != start)
                {
                    const quint32 from = m_places[place];
                    items[place] = std::move(items[from]);
                    m_places[place] = place;
                    place = from;
                }
                items[place] = std::move(held);
                m_places[place] = place;
            }
        }

        bool m_reverse = false;
        TextComparator m_comparator = nullptr;
        std::vector<quint32> m_places;
        std::vector<quint32> m_merged;  // the pass being merged
        qsizetype m_width = 0;  // the sorted runs' length; 0 while the runs are sorted
        qsizetype m_out = 0;  // the next place written: of the runs' sort, or of the pass being merged
        // the pair of runs being merged: the next place of each and their ends
        qsizetype m_left = 0;
        qsizetype m_leftEnd = 0;
        qsizetype m_right = 0;
        qsizetype m_pairEnd = 0;
    };

    class WindowOrders final : public QObject
    {
    public:
        static WindowOrders *instance()
        {
            static WindowOrders *orders = new WindowOrders(BitTorrent::Session::instance());
            return orders;
        }

        const std::vector<const BitTorrent::Torrent *> &torrents(const QString &column, const bool reverse, quint64 &version)
        {
            const auto it = std::ranges::find_if(m_orders, [&column, reverse](const Order &order)
            {
                return (order.column == column) && (order.reverse == reverse);
            });
            if (it != m_orders.end())
            {
                m_orders.splice(m_orders.begin(), m_orders, it);
                Order &order = m_orders.front();
                if (order.filling)
                    fill(order, true);
                else if (!isReported(column) && (order.age.elapsed() >= order.lifetime))
                    sortAll(order);
                else
                    update(order);
            }
            else
            {
                Order order {.column = column, .reverse = reverse};
                const auto opposite = std::ranges::find_if(m_orders, [&column, reverse](const Order &kept)
                {
                    return (kept.column == column) && (kept.reverse != reverse);
                });
                if ((opposite != m_orders.end()) && (isReported(column) || (opposite->age.elapsed() < opposite->lifetime)))
                {
                    if (opposite->filling)
                        fill(*opposite, true);
                    else
                        update(*opposite);
                    reverseOf(*opposite, order);
                }
                else
                {
                    sortAll(order);
                }
                makeRoom(order);
                m_orders.push_front(std::move(order));
            }
            version = m_orders.front().version;
            return m_orders.front().torrents;
        }

        static void prepare(const QString &column)
        {
            instance()->makeAhead(column);
        }

        // counts the torrents loaded and removed: a view holds the torrents' addresses
        quint64 generation() const
        {
            return m_generation;
        }

        quint64 metaGeneration() const
        {
            return m_metaGeneration;
        }

    private:
        struct Order
        {
            QString column {};
            bool reverse = false;
            TextComparator comparator = nullptr;
            std::vector<WindowItem> items {};
            std::vector<const BitTorrent::Torrent *> torrents {};
            QSet<const BitTorrent::Torrent *> loaded {};
            QSet<const BitTorrent::Torrent *> removed {};
            QSet<const BitTorrent::Torrent *> changed {};
            quint64 version = 0;
            QElapsedTimer age {};
            qint64 lifetime = 0;
            QList<BitTorrent::Torrent *> waiting {};
            bool filling = false;
            std::optional<PortionSort> sorting {};
        };

        explicit WindowOrders(BitTorrent::Session *session)
            : QObject(session)
        {
            // torrents added, and those restored at startup, which come only this way
            connect(session, &BitTorrent::Session::torrentsLoaded, this, [this](const QList<BitTorrent::Torrent *> &torrents)
            {
                ++m_generation;
                for (Order &order : m_orders)
                {
                    for (const BitTorrent::Torrent *torrent : torrents)
                        order.loaded.insert(torrent);
                }
            });
            connect(session, &BitTorrent::Session::torrentAboutToBeRemoved, this, [this](BitTorrent::Torrent *torrent)
            {
                ++m_generation;
                for (Order &order : m_orders)
                {
                    // a torrent that isn't merged in yet has no entry. If there is one with its address, it belongs to
                    // a torrent removed earlier and is still to be taken out
                    if (order.loaded.remove(torrent))
                        continue;
                    order.changed.remove(torrent);
                    order.removed.insert(torrent);
                }
            });
            // a status update changes no name, category, tags, date added or created, info hash or total size: an order
            // by such a column leaves it out (after many torrents are added, such updates come for all of them)
            connect(session, &BitTorrent::Session::torrentsUpdated, this, [this](const QList<BitTorrent::Torrent *> &torrents)
            {
                for (Order &order : m_orders)
                {
                    if (isStatusFree(order.column))
                        continue;
                    for (const BitTorrent::Torrent *torrent : torrents)
                    {
                        if (!order.loaded.contains(torrent))
                            order.changed.insert(torrent);
                    }
                }
            });
            const auto metaChanged = [this](BitTorrent::Torrent *torrent)
            {
                ++m_metaGeneration;
                markChanged(torrent);
            };
            connect(session, &BitTorrent::Session::torrentNameChanged, this, metaChanged);
            connect(session, &BitTorrent::Session::torrentMetadataReceived, this, metaChanged);
            connect(session, &BitTorrent::Session::torrentInfoHashChanged, this, metaChanged);
            connect(session, &BitTorrent::Session::torrentCategoryChanged, this, metaChanged);
            connect(session, &BitTorrent::Session::torrentTagAdded, this, metaChanged);
            connect(session, &BitTorrent::Session::torrentTagRemoved, this, metaChanged);
            connect(session, &BitTorrent::Session::torrentSavePathChanged, this, metaChanged);
            connect(session, &BitTorrent::Session::trackersAdded, this, metaChanged);
            connect(session, &BitTorrent::Session::trackersRemoved, this, metaChanged);
            connect(session, &BitTorrent::Session::trackersReset, this, metaChanged);
            connect(session, &BitTorrent::Session::subcategoriesSupportChanged, this, [this] { ++m_metaGeneration; });
            const auto changed = [this](BitTorrent::Torrent *torrent) { markChanged(torrent); };
            connect(session, &BitTorrent::Session::torrentStopped, this, changed);
            connect(session, &BitTorrent::Session::torrentStarted, this, changed);
            connect(session, &BitTorrent::Session::torrentFinished, this, changed);
        }

        // the columns whose values change only in the ways the session reports
        static bool isReported(const QString &column)
        {
            static const QSet<QString> reported {u""_s, u"priority"_s, u"name"_s, u"category"_s, u"tags"_s, u"tracker"_s
                , u"infohash_v1"_s, u"infohash_v2"_s, u"status"_s, u"state"_s, u"size"_s, u"total_size"_s, u"progress"_s
                , u"num_seeds"_s, u"num_leechs"_s, u"dlspeed"_s, u"upspeed"_s, u"ratio"_s, u"popularity"_s, u"added_on"_s
                , u"completion_on"_s, u"creation_date"_s, u"seen_complete"_s, u"downloaded"_s, u"uploaded"_s
                , u"downloaded_session"_s, u"uploaded_session"_s, u"amount_left"_s, u"completed"_s, u"time_active"_s
                , u"availability"_s, u"reannounce"_s};
            return reported.contains(column);
        }

        static bool isStatusFree(const QString &column)
        {
            static const QSet<QString> statusFree {u"name"_s, u"category"_s, u"tags"_s, u"added_on"_s, u"creation_date"_s
                , u"infohash_v1"_s, u"infohash_v2"_s, u"total_size"_s};
            return statusFree.contains(column);
        }

        void markChanged(const BitTorrent::Torrent *torrent)
        {
            for (Order &order : m_orders)
            {
                if (!order.loaded.contains(torrent))
                    order.changed.insert(torrent);
            }
        }

        void sortAll(Order &order)
        {
            const WindowCounts *counts = countsFor(order.column);
            QElapsedTimer timer;
            timer.start();
            const QList<BitTorrent::Torrent *> torrents = BitTorrent::Session::instance()->torrents();
            order.items.clear();
            order.items.reserve(torrents.size());
            for (const BitTorrent::Torrent *torrent : torrents)
                order.items.push_back(windowItem(torrent, order.column, counts));
            order.comparator = windowTextComparator(order.column, order.items);
            sortWindowItems(order.items, order.reverse, order.comparator);
            order.loaded.clear();
            order.removed.clear();
            order.changed.clear();
            publish(order);
            order.lifetime = std::max<qint64>(1000, (4 * timer.elapsed()));
            order.age.start();
        }

        void makeAhead(const QString &column)
        {
            const bool kept = std::ranges::any_of(m_orders, [&column](const Order &order)
            {
                return (order.column == column) && !order.reverse;
            });
            if (kept)
                return;
            Order order {.column = column, .reverse = false};
            order.waiting = BitTorrent::Session::instance()->torrents();
            order.items.reserve(order.waiting.size());
            order.filling = true;
            makeRoom(order);
            m_orders.push_front(std::move(order));
            fillSome(column);
        }

        static bool alwaysKept(const Order &order)
        {
            return (order.column == u"name") && !order.reverse;
        }

        void makeRoom(const Order &coming)
        {
            if (alwaysKept(coming))
                return;
            const auto others = std::ranges::count_if(m_orders, [](const Order &order) { return !alwaysKept(order); });
            if (others < 2)
                return;
            const auto oldest = std::ranges::find_if(m_orders.rbegin(), m_orders.rend()
                , [](const Order &order) { return !alwaysKept(order); });
            m_orders.erase(std::next(oldest).base());
        }

        void fillSome(const QString &column)
        {
            const auto it = std::ranges::find_if(m_orders, [&column](const Order &order)
            {
                return (order.column == column) && !order.reverse && order.filling;
            });
            if (it == m_orders.end())
                return;
            fill(*it, false);
            if (it->filling)
                QTimer::singleShot(0, this, [this, column] { fillSome(column); });
        }

        void fill(Order &order, const bool all)
        {
            const WindowCounts *counts = countsFor(order.column);
            for (qsizetype count = (all ? order.waiting.size() : 1000); (count > 0) && !order.waiting.isEmpty(); --count)
            {
                const BitTorrent::Torrent *torrent = order.waiting.takeLast();
                if (!order.removed.contains(torrent))
                    order.items.push_back(windowItem(torrent, order.column, counts));
            }
            if (!order.waiting.isEmpty())
                return;
            if (!order.sorting)
            {
                order.comparator = windowTextComparator(order.column, order.items);
                order.sorting.emplace(static_cast<qsizetype>(order.items.size()), order.reverse, order.comparator);
            }
            const qsizetype comparisons = all ? std::numeric_limits<qsizetype>::max() : 30000;
            if (!order.sorting->sortSome(order.items, comparisons))
                return;
            order.sorting.reset();
            order.filling = false;
            publish(order);
            order.lifetime = 1000;
            order.age.start();
            update(order);
        }

        void update(Order &order)
        {
            if (order.loaded.isEmpty() && order.removed.isEmpty() && order.changed.isEmpty())
                return;

            const WindowCounts *counts = countsFor(order.column);
            std::vector<WindowItem> again;
            bool moved = false;
            if (!order.removed.isEmpty() || !order.changed.isEmpty())
            {
                const auto taken = std::ranges::remove_if(order.items, [&order, &again, counts](const WindowItem &item)
                {
                    if (order.removed.contains(item.torrent))
                        return true;
                    if (!order.changed.contains(item.torrent))
                        return false;
                    WindowItem now = windowItem(item.torrent, order.column, counts);
                    if ((now.text == item.text) && (now.number == item.number) && (now.number2 == item.number2)
                        && (now.id == item.id))
                    {
                        return false;
                    }
                    again.push_back(std::move(now));
                    return true;
                });
                moved = !taken.empty();
                order.items.erase(taken.begin(), taken.end());
            }
            for (const BitTorrent::Torrent *torrent : asConst(order.loaded))
                again.push_back(windowItem(torrent, order.column, counts));
            if (!again.empty())
            {
                const auto less = [&order](const WindowItem &left, const WindowItem &right) -> bool
                {
                    return windowLess(left, right, order.reverse, order.comparator);
                };
                std::ranges::sort(again, less);
                std::vector<WindowItem> merged;
                merged.reserve(order.items.size() + again.size());
                std::ranges::merge(order.items, again, std::back_inserter(merged), less);
                order.items = std::move(merged);
                moved = true;
            }
            order.loaded.clear();
            order.removed.clear();
            order.changed.clear();
            if (moved)
                publish(order);
        }

        void reverseOf(const Order &from, Order &to)
        {
            to.comparator = from.comparator;
            to.items.assign(from.items.crbegin(), from.items.crend());
            for (auto first = to.items.begin(); first != to.items.end();)
            {
                auto last = std::next(first);
                while ((last != to.items.end()) && (windowCompare(*first, *last, to.comparator) == 0))
                    ++last;
                std::reverse(first, last);
                first = last;
            }
            to.lifetime = from.lifetime;
            to.age = from.age;
            publish(to);
        }

        void publish(Order &order)
        {
            order.torrents.clear();
            order.torrents.reserve(order.items.size());
            for (const WindowItem &item : order.items)
                order.torrents.push_back(item.torrent);
            order.version = ++m_versions;
        }

        std::list<Order> m_orders;
        quint64 m_versions = 0;
        quint64 m_generation = 0;
        quint64 m_metaGeneration = 0;
    };
}

void TorrentsController::prepareWindow()
{
    // the WebUI lists more torrents than this through torrents/window (dynamicTable.js: SERVER_SIDE_LIST_THRESHOLD)
    const qsizetype serverSideListThreshold = 10000;
    if (BitTorrent::Session::instance()->torrentsCount() > serverSideListThreshold)
    {
        // the counts, then the order by name, which takes longest and reads the names that the counts keep (before the
        // counts are done, it would count every torrent still waiting at once)
        WindowCounts::prepare([] { WindowOrders::prepare(u"name"_s); });
        WindowOrders::prepare(u"priority"_s);
    }
}

// One view of the transfer list: the torrents are filtered and sorted here, and only the requested rows are sent, with
// each filter's count over all torrents. A WebUI with very many torrents then never has to load all of them.
// GET params:
//   - filter, category, tag (string): as for torrents/info
//   - tracker (string): a tracker's host; empty means trackerless
//   - announce (string): "error" (tracker error), "other" (other announce error) or "warning"
//   - search (string): the text of the WebUI's filter box: each term has to be there ("term" or "+term") or must not
//     be there ("-term"); with regex=true it is a regular expression. searchField names the field that is searched
//     (name, save_path, infohash_v1, infohash_v2)
//   - sort (string), reverse (bool): the column to sort by, in the WebUI's order
//   - offset, limit (int): the rows to send (limit 1000 at most)
//   - hashesOnly (bool): every matching torrent's hash, in order, instead of rows; with a limit, those from offset on
//     (the rows between two places)
//   - hashes (string): only the given torrents ("|"-separated) that are in the view; with hashesOnly, also their
//     places in it (places)
//   - counts (bool): false leaves the counts out (rows that came into view)
//   - trackerUrls (string): a tracker's host: sends the URLs of all trackers on that host (trackerUrls) instead of the
//     view, for removing the host from all torrents
//   - token (string): the token of an earlier answer; if the content would be the same again, only unchanged (true)
//     and the token are sent
// The order, the view and the counts are kept up to date from the session's signals. Each answer for a view has a
// token, a digest of its content.
void TorrentsController::windowAction()
{
    if (const std::optional<QString> trackerHost = Utils::Dict::get(params(), u"trackerUrls"_s))
    {
        QSet<QString> urls;
        for (const BitTorrent::Torrent *torrent : asConst(BitTorrent::Session::instance()->torrents()))
        {
            const QList<BitTorrent::TrackerEntryStatus> trackers = torrent->trackers();
            for (const BitTorrent::TrackerEntryStatus &trackerStatus : trackers)
            {
                if (cachedTrackerHost(trackerStatus.url) == *trackerHost)
                    urls.insert(trackerStatus.url);
            }
        }
        QStringList sortedUrls {urls.cbegin(), urls.cend()};
        sortedUrls.sort();
        setResult(QJsonObject {{u"trackerUrls"_s, QJsonArray::fromStringList(sortedUrls)}});
        return;
    }

    const QString filter {params()[u"filter"_s]};
    const std::optional<QString> category = Utils::Dict::get(params(), u"category"_s);
    const std::optional<Tag> tag = getOptionalTag(params(), u"tag"_s);
    const std::optional<QString> tracker = Utils::Dict::get(params(), u"tracker"_s);
    const QString announce {params()[u"announce"_s]};
    const QString search = params()[u"search"_s].trimmed().toLower();
    const QString searchField = params().value(u"searchField"_s, u"name"_s);
    const bool regex = parseBool(params()[u"regex"_s]).value_or(false);
    const QString sortedColumn {params()[u"sort"_s]};
    const bool reverse = parseBool(params()[u"reverse"_s]).value_or(false);
    const bool hashesOnly = parseBool(params()[u"hashesOnly"_s]).value_or(false);
    const bool withCounts = parseBool(params()[u"counts"_s]).value_or(true);
    const qsizetype limit = std::clamp<qsizetype>(params()[u"limit"_s].toLongLong(), 0, 1000);
    qsizetype offset = std::max<qsizetype>(0, params()[u"offset"_s].toLongLong());

    std::optional<BitTorrent::TorrentAnnounceStatus> announceStatus;
    if (announce == u"error")
        announceStatus = BitTorrent::TorrentAnnounceStatusFlag::HasTrackerError;
    else if (announce == u"other")
        announceStatus = BitTorrent::TorrentAnnounceStatusFlag::HasOtherError;
    else if (announce == u"warning")
        announceStatus = BitTorrent::TorrentAnnounceStatusFlag::HasWarning;
    else if (!announce.isEmpty())
        throw APIError(APIErrorType::BadParams, tr("'%1' parameter has invalid value").arg(u"announce"_s));
    const TorrentFilter torrentFilter {parseTorrentStatus(filter), TorrentFilter::AnyID, category, tag, {}, tracker, announceStatus};

    static const QSet<QString> searchFields {u"name"_s, u"save_path"_s, u"infohash_v1"_s, u"infohash_v2"_s};
    if (!searchFields.contains(searchField))
        throw APIError(APIErrorType::BadParams, tr("'%1' parameter has invalid value").arg(u"searchField"_s));

    const WindowCounts *windowCounts = WindowCounts::instance();

    const QRegularExpression searchRegex = regex
        ? QRegularExpression(search, QRegularExpression::CaseInsensitiveOption) : QRegularExpression();
    const QStringList terms = regex ? QStringList() : search.split(u' ', Qt::SkipEmptyParts);
    const auto searchText = [&searchField, windowCounts](const BitTorrent::Torrent *torrent) -> QString
    {
        if (searchField == u"save_path")
            return torrent->savePath().toString().toLower();
        if (searchField == u"infohash_v1")
            return torrent->infoHash().v1().toString().toLower();
        if (searchField == u"infohash_v2")
            return torrent->infoHash().v2().toString().toLower();
        return windowCounts->lowerName(torrent);
    };
    const auto matchesSearch = [&](const BitTorrent::Torrent *torrent) -> bool
    {
        if (search.isEmpty())
            return true;
        const QString text = searchText(torrent);
        if (regex)
            return searchRegex.isValid() && searchRegex.match(text).hasMatch();
        return std::ranges::all_of(terms, [&text](QString term)
        {
            const bool excluded = term.startsWith(u'-');
            if ((excluded || term.startsWith(u'+')) && (term.size() == 1))
                return true;
            if (excluded || term.startsWith(u'+'))
                term.remove(0, 1);
            return text.contains(term) != excluded;
        });
    };

    struct ViewCache
    {
        QString key;
        QString base;
        QString search;
        quint64 generation = 0;
        bool valid = false;
        QElapsedTimer age;
        qint64 lifetime = 0;
    };
    static ViewCache viewCache;
    static std::vector<const BitTorrent::Torrent *> filtered;

    WindowOrders *windowOrders = WindowOrders::instance();
    quint64 orderVersion = 0;
    const std::vector<const BitTorrent::Torrent *> &order = windowOrders->torrents(sortedColumn, reverse, orderVersion);

    const WindowCounts::SidebarFilter sidebar = windowCounts->sidebarFilter(torrentFilter, filter, category, tag, tracker, announceStatus);
    const auto matches = [windowCounts, &sidebar, &matchesSearch](const BitTorrent::Torrent *torrent) -> bool
    {
        return windowCounts->passes(torrent, sidebar) && matchesSearch(torrent);
    };
    const bool unfiltered = ((filter.isEmpty() || (filter == u"all")) && !category && !tag && !tracker
        && announce.isEmpty() && search.isEmpty());
    const std::vector<const BitTorrent::Torrent *> *view = &order;
    if (!unfiltered)
    {
        const bool readsStatus = (!filter.isEmpty() && (filter != u"all")) || !announce.isEmpty();
        const QStringList viewBaseParts {filter, (category ? (u'=' + *category) : u"-"_s), (tag ? (u'=' + tag->toString()) : u"-"_s)
            , (tracker ? (u'=' + *tracker) : u"-"_s), announce, searchField, (regex ? u"r"_s : u""_s)
            , QString::number(orderVersion), QString::number(windowOrders->metaGeneration())
            , (readsStatus ? QString::number(windowCounts->statusGeneration()) : QString())};
        const QString viewBase = viewBaseParts.join(u'\x1F');
        const QString viewKey = viewBase + u'\x1F' + search;
        // not every change of a save path or of a single tracker's state is reported
        const bool isReported = ((searchField != u"save_path") || search.isEmpty()) && (!tracker || announce.isEmpty());
        const bool fresh = viewCache.valid && (viewCache.generation == windowOrders->generation())
            && (isReported || (viewCache.age.elapsed() < viewCache.lifetime));
        if (!fresh || (viewCache.key != viewKey))
        {
            QElapsedTimer timer;
            timer.start();
            const bool narrows = fresh && (viewCache.base == viewBase) && !regex && !viewCache.search.isEmpty()
                && search.startsWith(viewCache.search) && !search.contains(u'-');
            std::vector<const BitTorrent::Torrent *> matching;
            for (const BitTorrent::Torrent *torrent : (narrows ? filtered : order))
            {
                if (matches(torrent))
                    matching.push_back(torrent);
            }
            filtered = std::move(matching);
            viewCache = {.key = viewKey, .base = viewBase, .search = search, .generation = windowOrders->generation()
                , .valid = true, .age = {}, .lifetime = std::max<qint64>(1000, (4 * timer.elapsed()))};
            viewCache.age.start();
        }
        view = &filtered;
    }

    const bool restricted = params().contains(u"hashes"_s);
    std::vector<const BitTorrent::Torrent *> asked;
    std::vector<qsizetype> places;
    if (restricted)
    {
        TorrentIDSet ids;
        for (const QString &hash : asConst(params()[u"hashes"_s].split(u'|', Qt::SkipEmptyParts)))
            ids.insert(BitTorrent::TorrentID::fromString(hash));
        for (qsizetype place = 0; place < static_cast<qsizetype>(view->size()); ++place)
        {
            if (ids.contains(BitTorrent::TorrentID(windowCounts->id((*view)[place]))))
            {
                asked.push_back((*view)[place]);
                places.push_back(place);
            }
        }
    }
    const std::vector<const BitTorrent::Torrent *> &answered = restricted ? asked : *view;

    const auto total = static_cast<qsizetype>(answered.size());
    QJsonObject result;
    result[u"total"_s] = total;
    if (hashesOnly)
    {
        const bool ranged = params().contains(u"limit"_s);
        const qsizetype first = ranged ? std::min(offset, total) : 0;
        const qsizetype count = ranged
            ? std::min((total - first), std::max<qsizetype>(0, params()[u"limit"_s].toLongLong())) : total;
        QJsonArray hashes;
        QJsonArray placesInView;
        for (qsizetype i = first; i < (first + count); ++i)
        {
            hashes.append(BitTorrent::TorrentID(windowCounts->id(answered[i])).toString());
            if (restricted)
                placesInView.append(places[i]);
        }
        result[u"hashes"_s] = hashes;
        if (restricted)
            result[u"places"_s] = placesInView;
        if (ranged)
            result[u"offset"_s] = first;
    }
    else
    {
        offset = std::min(offset, total);
        const qsizetype end = std::min(total, (offset + limit));

        QJsonArray rows;
        for (qsizetype i = offset; i < end; ++i)
        {
            const BitTorrent::Torrent *torrent = answered[i];
            QVariantMap row = serialize(*torrent);
            const BitTorrent::TorrentAnnounceStatus status = torrent->announceStatus();
            row[u"has_tracker_warning"_s] = status.testFlag(BitTorrent::TorrentAnnounceStatusFlag::HasWarning);
            row[u"has_tracker_error"_s] = status.testFlag(BitTorrent::TorrentAnnounceStatusFlag::HasTrackerError);
            row[u"has_other_announce_error"_s] = status.testFlag(BitTorrent::TorrentAnnounceStatusFlag::HasOtherError);
            rows.append(QJsonObject::fromVariantMap(row));
        }
        result[u"offset"_s] = offset;
        result[u"torrents"_s] = rows;
    }
    if (withCounts)
        result[u"counts"_s] = windowCounts->toJson();
    const QString token = QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(result).toJson(QJsonDocument::Compact)
        , QCryptographicHash::Sha1).toHex());
    if (params()[u"token"_s] == token)
    {
        setResult(QJsonObject {{u"unchanged"_s, true}, {u"token"_s, token}});
        return;
    }
    result[u"token"_s] = token;
    setResult(result);
}

// Returns the properties for a torrent in JSON format.
// The return value is a JSON-formatted dictionary.
// The dictionary keys are:
//   - "time_elapsed": Torrent elapsed time
//   - "seeding_time": Torrent elapsed time while complete
//   - "eta": Torrent ETA
//   - "nb_connections": Torrent connection count
//   - "nb_connections_limit": Torrent connection count limit
//   - "total_downloaded": Total data uploaded for torrent
//   - "total_downloaded_session": Total data downloaded this session
//   - "total_uploaded": Total data uploaded for torrent
//   - "total_uploaded_session": Total data uploaded this session
//   - "dl_speed": Torrent download speed
//   - "dl_speed_avg": Torrent average download speed
//   - "up_speed": Torrent upload speed
//   - "up_speed_avg": Torrent average upload speed
//   - "dl_limit": Torrent download limit
//   - "up_limit": Torrent upload limit
//   - "total_wasted": Total data wasted for torrent
//   - "seeds": Torrent connected seeds
//   - "seeds_total": Torrent total number of seeds
//   - "peers": Torrent connected peers
//   - "peers_total": Torrent total number of peers
//   - "share_ratio": Torrent share ratio
//   - "popularity": Torrent popularity
//   - "availability": Torrent distributed copies
//   - "reannounce": Torrent next reannounce time
//   - "total_size": Torrent total size
//   - "pieces_num": Torrent pieces count
//   - "piece_size": Torrent piece size
//   - "pieces_have": Torrent pieces have
//   - "created_by": Torrent creator
//   - "last_seen": Torrent last seen complete
//   - "addition_date": Torrent addition date
//   - "completion_date": Torrent completion date
//   - "creation_date": Torrent creation date
//   - "save_path": Torrent save path
//   - "download_path": Torrent download path
//   - "comment": Torrent comment
//   - "infohash_v1": Torrent v1 infohash (or empty string for v2 torrents)
//   - "infohash_v2": Torrent v2 infohash (or empty string for v1 torrents)
//   - "hash": Torrent TorrentID (infohashv1 for v1 torrents, truncated infohashv2 for v2/hybrid torrents)
//   - "name": Torrent name
void TorrentsController::propertiesAction()
{
    requireParams({u"hash"_s});

    const auto id = BitTorrent::TorrentID::fromString(params()[u"hash"_s]);
    const BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->getTorrent(id);
    if (!torrent)
        throw APIError(APIErrorType::NotFound);

    const BitTorrent::InfoHash infoHash = torrent->infoHash();
    const qlonglong totalDownload = torrent->totalDownload();
    const qlonglong totalUpload = torrent->totalUpload();
    const qlonglong dlDuration = torrent->activeTime() - torrent->finishedTime();
    const qlonglong ulDuration = torrent->activeTime();
    const int downloadLimit = torrent->downloadLimit();
    const int uploadLimit = torrent->uploadLimit();
    const qreal ratio = torrent->realRatio();
    const qreal popularity = torrent->popularity();
    const bool hasMetadata = torrent->hasMetadata();
    const bool isPrivate = torrent->isPrivate();

    const QJsonObject ret
    {
        {KEY_TORRENT_INFOHASHV1, infoHash.v1().toString()},
        {KEY_TORRENT_INFOHASHV2, infoHash.v2().toString()},
        {KEY_TORRENT_NAME, torrent->name()},
        {KEY_TORRENT_ID, torrent->id().toString()},
        {KEY_PROP_TIME_ELAPSED, torrent->activeTime()},
        {KEY_PROP_SEEDING_TIME, torrent->finishedTime()},
        {KEY_PROP_ETA, torrent->eta()},
        {KEY_PROP_CONNECT_COUNT, torrent->connectionsCount()},
        {KEY_PROP_CONNECT_COUNT_LIMIT, torrent->connectionsLimit()},
        {KEY_PROP_DOWNLOADED, totalDownload},
        {KEY_PROP_DOWNLOADED_SESSION, torrent->totalPayloadDownload()},
        {KEY_PROP_UPLOADED, totalUpload},
        {KEY_PROP_UPLOADED_SESSION, torrent->totalPayloadUpload()},
        {KEY_PROP_DL_SPEED, torrent->downloadPayloadRate()},
        {KEY_PROP_DL_SPEED_AVG, ((dlDuration > 0) ? (totalDownload / dlDuration) : -1)},
        {KEY_PROP_UP_SPEED, torrent->uploadPayloadRate()},
        {KEY_PROP_UP_SPEED_AVG, ((ulDuration > 0) ? (totalUpload / ulDuration) : -1)},
        {KEY_PROP_DL_LIMIT, ((downloadLimit > 0) ? downloadLimit : -1)},
        {KEY_PROP_UP_LIMIT, ((uploadLimit > 0) ? uploadLimit : -1)},
        {KEY_PROP_WASTED, torrent->wastedSize()},
        {KEY_PROP_SEEDS, torrent->seedsCount()},
        {KEY_PROP_SEEDS_TOTAL, torrent->totalSeedsCount()},
        {KEY_PROP_PEERS, torrent->leechsCount()},
        {KEY_PROP_PEERS_TOTAL, torrent->totalLeechersCount()},
        {KEY_PROP_RATIO, ((ratio >= BitTorrent::Torrent::MAX_RATIO) ? -1 : ratio)},
        {KEY_PROP_POPULARITY, ((popularity >= BitTorrent::Torrent::MAX_RATIO) ? -1 : popularity)},
        {KEY_TORRENT_AVAILABILITY, torrent->distributedCopies()},
        {KEY_PROP_REANNOUNCE, torrent->nextAnnounce()},
        {KEY_PROP_TOTAL_SIZE, torrent->totalSize()},
        {KEY_PROP_PIECES_NUM, torrent->piecesCount()},
        {KEY_PROP_PIECE_SIZE, torrent->pieceLength()},
        {KEY_PROP_PIECES_HAVE, torrent->piecesHave()},
        {KEY_PROP_CREATED_BY, torrent->creator()},
        {KEY_PROP_IS_PRIVATE, torrent->isPrivate()}, // used for maintaining backward compatibility
        {KEY_PROP_PRIVATE, (hasMetadata ? isPrivate : QJsonValue())},
        {KEY_PROP_ADDITION_DATE, Utils::DateTime::toSecsSinceEpoch(torrent->addedTime())},
        {KEY_PROP_LAST_SEEN, Utils::DateTime::toSecsSinceEpoch(torrent->lastSeenComplete())},
        {KEY_PROP_COMPLETION_DATE, Utils::DateTime::toSecsSinceEpoch(torrent->completedTime())},
        {KEY_PROP_CREATION_DATE, Utils::DateTime::toSecsSinceEpoch(torrent->creationDate())},
        {KEY_PROP_SAVE_PATH, torrent->savePath().toString()},
        {KEY_PROP_DOWNLOAD_PATH, torrent->downloadPath().toString()},
        {KEY_PROP_COMMENT, torrent->comment()},
        {KEY_PROP_HAS_METADATA, torrent->hasMetadata()},
        {KEY_PROP_PROGRESS, torrent->progress()}
    };

    setResult(ret);
}

// Returns the trackers for a torrent in JSON format.
// The return value is a JSON-formatted list of dictionaries.
// The dictionary keys are:
//   - "url": Tracker URL
//   - "status": Tracker status
//   - "tier": Tracker tier
//   - "num_peers": Number of peers this torrent is currently connected to
//   - "num_seeds": Number of peers that have the whole file
//   - "num_leeches": Number of peers that are still downloading
//   - "num_downloaded": Tracker downloaded count
//   - "msg": Tracker message (last)
void TorrentsController::trackersAction()
{
    requireParams({u"hash"_s});

    const auto id = BitTorrent::TorrentID::fromString(params()[u"hash"_s]);
    const BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->getTorrent(id);
    if (!torrent)
        throw APIError(APIErrorType::NotFound);

    QJsonArray trackersList = getStickyTrackers(torrent);

    // merge QJsonArray
    for (const auto &tracker : asConst(getTrackers(torrent)))
        trackersList.append(tracker);

    setResult(trackersList);
}

// Returns the web seeds for a torrent in JSON format.
// The return value is a JSON-formatted list of dictionaries.
// The dictionary keys are:
//   - "url": Web seed URL
void TorrentsController::webseedsAction()
{
    requireParams({u"hash"_s});

    const auto id = BitTorrent::TorrentID::fromString(params()[u"hash"_s]);
    BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->getTorrent(id);
    if (!torrent)
        throw APIError(APIErrorType::NotFound);

    QJsonArray webSeedList;
    for (const QUrl &webseed : asConst(torrent->urlSeeds()))
    {
        webSeedList.append(QJsonObject
        {
            {KEY_WEBSEED_URL, webseed.toString()}
        });
    }

    setResult(webSeedList);
}

void TorrentsController::addWebSeedsAction()
{
    requireParams({u"hash"_s, u"urls"_s});
    const QStringList paramUrls = params()[u"urls"_s].split(u'|', Qt::SkipEmptyParts);

    const auto id = BitTorrent::TorrentID::fromString(params()[u"hash"_s]);
    BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->getTorrent(id);
    if (!torrent)
        throw APIError(APIErrorType::NotFound);

    QList<QUrl> urls;
    urls.reserve(paramUrls.size());
    for (const QString &urlStr : paramUrls)
    {
        const auto result = validateWebSeedUrl(urlStr);
        if (!result)
            throw APIError(APIErrorType::BadParams, result.error());
        urls << result.value();
    }

    torrent->addUrlSeeds(urls);

    setResult(QString());
}

void TorrentsController::editWebSeedAction()
{
    requireParams({u"hash"_s, u"origUrl"_s, u"newUrl"_s});

    const auto id = BitTorrent::TorrentID::fromString(params()[u"hash"_s]);
    const QString origUrlStr = params()[u"origUrl"_s];
    const QString newUrlStr = params()[u"newUrl"_s];

    BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->getTorrent(id);
    if (!torrent)
        throw APIError(APIErrorType::NotFound);

    const auto origUrlResult = validateWebSeedUrl(origUrlStr);
    if (!origUrlResult)
        throw APIError(APIErrorType::BadParams, origUrlResult.error());
    const QUrl origUrl = origUrlResult.value();

    const auto newUrlResult = validateWebSeedUrl(newUrlStr);
    if (!newUrlResult)
        throw APIError(APIErrorType::BadParams, newUrlResult.error());
    const QUrl newUrl = newUrlResult.value();

    if (newUrl != origUrl)
    {
        if (!torrent->urlSeeds().contains(origUrl))
            throw APIError(APIErrorType::Conflict, tr("\"%1\" is not an existing URL").arg(origUrl.toString()));

        torrent->removeUrlSeeds({origUrl});
        torrent->addUrlSeeds({newUrl});
    }

    setResult(QString());
}

void TorrentsController::removeWebSeedsAction()
{
    requireParams({u"hash"_s, u"urls"_s});
    const QStringList paramUrls = params()[u"urls"_s].split(u'|', Qt::SkipEmptyParts);

    const auto id = BitTorrent::TorrentID::fromString(params()[u"hash"_s]);
    BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->getTorrent(id);
    if (!torrent)
        throw APIError(APIErrorType::NotFound);

    QList<QUrl> urls;
    urls.reserve(paramUrls.size());
    for (const QString &urlStr : paramUrls)
    {
        const auto result = validateWebSeedUrl(urlStr);
        if (!result)
            throw APIError(APIErrorType::BadParams, result.error());
        urls << result.value();
    }

    torrent->removeUrlSeeds(urls);

    setResult(QString());
}

// Returns the files in a torrent in JSON format.
// The return value is a JSON-formatted list of dictionaries.
// The dictionary keys are:
//   - "index": File index
//   - "name": File name
//   - "size": File size
//   - "progress": File progress
//   - "priority": File priority
//   - "is_seed": Flag indicating if torrent is seeding/complete
//   - "piece_range": Piece index range, the first number is the starting piece index
//        and the second number is the ending piece index (inclusive)
void TorrentsController::filesAction()
{
    requireParams({u"hash"_s});

    const auto id = BitTorrent::TorrentID::fromString(params()[u"hash"_s]);
    const BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->getTorrent(id);
    if (!torrent)
        throw APIError(APIErrorType::NotFound);
    if (!torrent->hasMetadata())
        return setResult(QJsonArray{});

    QList<int> fileIndexes;
    const auto idxIt = params().constFind(u"indexes"_s);
    if (idxIt != params().cend())
    {
        const int filesCount = torrent->filesCount();
        const QStringList indexStrings = idxIt.value().split(u'|');
        fileIndexes.reserve(indexStrings.size());
        for (const QString &indexString : indexStrings)
        {
            bool ok = false;
            const int index = indexString.toInt(&ok);
            if (!ok || (index < 0))
                throw APIError(APIErrorType::Conflict, tr("\"%1\" is not a valid file index.").arg(indexString));
            if (index >= filesCount)
                throw APIError(APIErrorType::Conflict, tr("Index %1 is out of bounds.").arg(indexString));
            fileIndexes.push_back(index);
        }
    }

    QJsonArray fileList = getFiles(torrent, fileIndexes);
    if (!fileList.isEmpty())
    {
        QJsonObject firstFile = fileList[0].toObject();
        firstFile[KEY_FILE_IS_SEED] = torrent->isFinished();
        fileList[0] = firstFile;
    }

    setResult(fileList);
}

// Returns an array of hashes (of each pieces respectively) for a torrent in JSON format.
// The return value is a JSON-formatted array of strings (hex strings).
void TorrentsController::pieceHashesAction()
{
    requireParams({u"hash"_s});

    const auto id = BitTorrent::TorrentID::fromString(params()[u"hash"_s]);
    BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->getTorrent(id);
    if (!torrent)
        throw APIError(APIErrorType::NotFound);

    QJsonArray pieceHashes;
    if (torrent->hasMetadata())
    {
        const QList<QByteArray> hashes = torrent->info().pieceHashes();
        for (const QByteArray &hash : hashes)
            pieceHashes.append(QString::fromLatin1(hash.toHex()));
    }

    setResult(pieceHashes);
}

// Returns an array of states (of each pieces respectively) for a torrent in JSON format.
// The return value is a JSON-formatted array of ints.
// 0: piece not downloaded
// 1: piece requested or downloading
// 2: piece already downloaded
void TorrentsController::pieceStatesAction()
{
    requireParams({u"hash"_s});

    const auto id = BitTorrent::TorrentID::fromString(params()[u"hash"_s]);
    BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->getTorrent(id);
    if (!torrent)
        throw APIError(APIErrorType::NotFound);

    QJsonArray pieceStates;
    const QBitArray states = torrent->pieces();
    for (qsizetype i = 0; i < states.size(); ++i)
        pieceStates.append(static_cast<int>(states[i]) * 2);

    const QBitArray dlstates = torrent->fetchDownloadingPieces().takeResult();
    for (qsizetype i = 0; i < states.size(); ++i)
    {
        if (dlstates[i])
            pieceStates[i] = 1;
    }

    setResult(pieceStates);
}

// Returns an array of availability counts for each piece of a torrent in JSON format.
// Each value represents the number of peers that have that piece.
void TorrentsController::pieceAvailabilityAction()
{
    requireParams({u"hash"_s});

    const auto id = BitTorrent::TorrentID::fromString(params()[u"hash"_s]);
    const BitTorrent::Torrent *torrent = BitTorrent::Session::instance()->getTorrent(id);
    if (!torrent)
        throw APIError(APIErrorType::NotFound);

    const QList<int> avail = torrent->fetchPieceAvailability().takeResult();
    QJsonArray pieceAvailability;
    for (const int count : avail)
        pieceAvailability.append(count);

    setResult(pieceAvailability);
}

void TorrentsController::addAction()
{
    const QStringList urls = params()[u"urls"_s].split(u'\n', Qt::SkipEmptyParts);

    const bool seedMode = parseBool(params()[u"seedMode"_s]).value_or(false);
    const bool seqDownload = parseBool(params()[u"sequentialDownload"_s]).value_or(false);
    const bool firstLastPiece = parseBool(params()[u"firstLastPiecePrio"_s]).value_or(false);
    const bool addForced = parseBool(params()[u"forced"_s]).value_or(false);
    const std::optional<bool> addToQueueTop = parseBool(params()[u"addToTopOfQueue"_s]);
    const std::optional<bool> addStopped = parseBool(params()[u"stopped"_s]);
    const QString savepath = params()[u"savepath"_s].trimmed();
    const QString downloadPath = params()[u"downloadPath"_s].trimmed();
    const std::optional<bool> useDownloadPath = parseBool(params()[u"useDownloadPath"_s]);
    const QString category = params()[u"category"_s];
    const QStringList tags = params()[u"tags"_s].split(u',', Qt::SkipEmptyParts);
    const QString torrentName = params()[u"rename"_s].trimmed();
    const int upLimit = parseInt(params()[u"upLimit"_s]).value_or(-1);
    const int dlLimit = parseInt(params()[u"dlLimit"_s]).value_or(-1);
    const double ratioLimit = parseDouble(params()[u"ratioLimit"_s]).value_or(BitTorrent::DEFAULT_RATIO_LIMIT);
    const int seedingTimeLimit = parseInt(params()[u"seedingTimeLimit"_s]).value_or(BitTorrent::DEFAULT_SEEDING_TIME_LIMIT);
    const int inactiveSeedingTimeLimit = parseInt(params()[u"inactiveSeedingTimeLimit"_s]).value_or(BitTorrent::DEFAULT_SEEDING_TIME_LIMIT);
    const BitTorrent::ShareLimitsMode shareLimitsMode = Utils::String::toEnum(params()[u"shareLimitsMode"_s], BitTorrent::ShareLimitsMode::Default);
    const BitTorrent::ShareLimitAction shareLimitAction = Utils::String::toEnum(params()[u"shareLimitAction"_s], BitTorrent::ShareLimitAction::Default);
    const std::optional<bool> autoTMM = parseBool(params()[u"autoTMM"_s]);

    const QString stopConditionParam = params()[u"stopCondition"_s];
    const std::optional<BitTorrent::Torrent::StopCondition> stopCondition = (!stopConditionParam.isEmpty()
            ? Utils::String::toEnum(stopConditionParam, BitTorrent::Torrent::StopCondition::None)
            : std::optional<BitTorrent::Torrent::StopCondition> {});

    const QString contentLayoutParam = params()[u"contentLayout"_s];
    const std::optional<BitTorrent::TorrentContentLayout> contentLayout = (!contentLayoutParam.isEmpty()
            ? Utils::String::toEnum(contentLayoutParam, BitTorrent::TorrentContentLayout::Original)
            : std::optional<BitTorrent::TorrentContentLayout> {});

    const DataList &torrents = data();

    QList<BitTorrent::DownloadPriority> filePriorities;
    const QStringList filePrioritiesParam = params()[u"filePriorities"_s].split(u',', Qt::SkipEmptyParts);
    if (!filePrioritiesParam.isEmpty())
    {
        if (urls.size() > 1)
            throw APIError(APIErrorType::BadParams, tr("Cannot specify filePriorities when adding multiple torrents"));
        if (!torrents.isEmpty())
            throw APIError(APIErrorType::BadParams, tr("Cannot specify filePriorities when uploading torrent files"));

        filePriorities.reserve(filePrioritiesParam.size());
        for (const QString &priorityStr : filePrioritiesParam)
        {
            const nonstd::expected<BitTorrent::DownloadPriority, QString> result = parseDownloadPriority(priorityStr);
            if (!result)
                throw APIError(APIErrorType::BadParams, result.error());
            filePriorities << result.value();
        }
    }

    const QString downloaderParam = params()[u"downloader"_s];
    if (!downloaderParam.isEmpty() && !SearchPluginManager::instance()->allPlugins().contains(downloaderParam))
        throw APIError(APIErrorType::BadParams, tr("`downloader` must be a valid search plugin"));

    BitTorrent::AddTorrentParams addTorrentParams
    {
        .name = torrentName,
        .category = category,
        .tags = {tags.cbegin(), tags.cend()},
        .savePath = Path(savepath),
        .useDownloadPath = useDownloadPath,
        .downloadPath = Path(downloadPath),
        .sequential = seqDownload,
        .firstLastPiecePriority = firstLastPiece,
        .addForced = addForced,
        .addToQueueTop = addToQueueTop,
        .addStopped = addStopped,
        .stopCondition = stopCondition,
        .filePaths = {},
        .filePriorities = {},
        .seedMode = seedMode,
        .contentLayout = contentLayout,
        .useAutoTMM = autoTMM,
        .uploadLimit = upLimit,
        .downloadLimit = dlLimit,
        .shareLimits =
        {
            .ratioLimit = ratioLimit,
            .seedingTimeLimit = seedingTimeLimit,
            .inactiveSeedingTimeLimit = inactiveSeedingTimeLimit,
            .mode = shareLimitsMode,
            .action = shareLimitAction
        },
        .sslParameters =
        {
            .certificate = QSslCertificate(params()[KEY_PROP_SSL_CERTIFICATE].toLatin1()),
            .privateKey = Utils::SSLKey::load(params()[KEY_PROP_SSL_PRIVATEKEY].toLatin1()),
            .dhParams = params()[KEY_PROP_SSL_DHPARAMS].toLatin1()
        }
    };


    int pending = 0;
    int failure = 0;
    QList<BitTorrent::TorrentID> addedTorrentIDs;
    addedTorrentIDs.reserve(urls.size() + torrents.size());
    for (QString url : urls)
    {
        url = url.trimmed();
        if (url.isEmpty())
            continue;

        BitTorrent::InfoHash infoHash;
        if (const auto iter = m_torrentSourceCache.constFind(url); iter != m_torrentSourceCache.constEnd())
            infoHash = iter.value();
        else if (const auto sourceTorrentDescr = BitTorrent::TorrentDescriptor::parse(url))
            infoHash = sourceTorrentDescr.value().infoHash();

        const BitTorrent::TorrentID torrentID = infoHash.toTorrentID();
        if (const BitTorrent::TorrentDescriptor &torrentDescr = m_torrentMetadataCache.value(torrentID); torrentDescr.info().has_value())
        {
            if (!filePriorities.isEmpty())
            {
                const BitTorrent::TorrentInfo &info = torrentDescr.info().value();
                if (filePriorities.size() != info.filesCount())
                    throw APIError(APIErrorType::BadParams, tr("Length of filePriorities must equal number of files in torrent"));

                addTorrentParams.filePriorities = filePriorities;
            }

            if (BitTorrent::Session::instance()->addTorrent(torrentDescr, addTorrentParams))
            {
                addedTorrentIDs.append(torrentID);
            }
            else
            {
                ++failure;
            }
        }
        else if (!downloaderParam.isEmpty() && !infoHash.isValid())
        {
            if (!filePriorities.isEmpty())
                throw APIError(APIErrorType::BadParams, tr("`filePriorities` may only be specified when metadata has already been fetched"));

            SearchDownloadHandler *downloadHandler = SearchPluginManager::instance()->downloadTorrent(downloaderParam, url);
            connect(downloadHandler, &SearchDownloadHandler::downloadFinished
                    , this, [this, addTorrentParams](const QString &torrentFilePath)
            {
                app()->addTorrentManager()->addTorrent(torrentFilePath, addTorrentParams);
            });
            connect(downloadHandler, &SearchDownloadHandler::downloadFinished, downloadHandler, &SearchDownloadHandler::deleteLater);

            ++pending;
        }
        else
        {
            if (!filePriorities.isEmpty())
                throw APIError(APIErrorType::BadParams, tr("`filePriorities` may only be specified when metadata has already been fetched"));

            if (app()->addTorrentManager()->addTorrent(url, addTorrentParams))
            {
                if (infoHash.isValid())
                {
                    addedTorrentIDs.append(torrentID);
                }
                else
                {
                    ++pending;
                }
            }
            else
            {
                ++failure;
            }
        }
        m_torrentSourceCache.remove(url);
        m_torrentMetadataCache.remove(torrentID);
    }

    // process uploaded .torrent files
    for (const Http::UploadedFile &torrent : torrents)
    {
        if (const auto loadResult = BitTorrent::TorrentDescriptor::load(torrent.data))
        {
            const BitTorrent::TorrentDescriptor &torrentDescr = loadResult.value();
            if (BitTorrent::Session::instance()->addTorrent(torrentDescr, addTorrentParams))
            {
                addedTorrentIDs.append(torrentDescr.infoHash().toTorrentID());
            }
            else
            {
                ++failure;
            }
        }
        else
        {
            throw APIError(APIErrorType::BadData, tr("Error: '%1' is not a valid torrent file.").arg(torrent.filename));
        }
    }

    if (!addedTorrentIDs.isEmpty() || (pending > 0))
    {
        QJsonArray ids;
        for (const BitTorrent::TorrentID &torrentID : addedTorrentIDs)
            ids.append(torrentID.toString());

        setResult(QJsonObject {
            {u"success_count"_s, addedTorrentIDs.size()},
            {u"failure_count"_s, failure},
            {u"pending_count"_s, pending},
            {u"added_torrent_ids"_s, ids},
        });
        if (pending > 0)
            setStatus(APIStatus::Async);
    }
    else
    {
        throw APIError(APIErrorType::Conflict);
    }
}

void TorrentsController::addTrackersAction()
{
    requireParams({u"hash"_s, u"urls"_s});
    const QList<BitTorrent::TrackerEntry> trackers = BitTorrent::parseTrackerEntries(params()[u"urls"_s]);
    const QStringList idStrings = params()[u"hash"_s].split(u'|');

    applyToTorrents(idStrings, [&trackers](BitTorrent::Torrent *const torrent) { torrent->addTrackers(trackers); });
}

void TorrentsController::editTrackerAction()
{
    requireParams({u"hash"_s, u"url"_s});

    const auto id = BitTorrent::TorrentID::fromString(params()[u"hash"_s]);
    const QString origUrl = params()[u"url"_s];
    const std::optional<QString> newUrlParam = Utils::Dict::get(params(), u"newUrl"_s);
    const std::optional<QString> newTierParam = Utils::Dict::get(params(), u"tier"_s);

    BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->getTorrent(id);
    if (!torrent)
        throw APIError(APIErrorType::NotFound);
    if (!newUrlParam && !newTierParam)
        throw APIError(APIErrorType::BadParams, tr("Must specify at least one of [newUrl, tier]"));

    std::optional<int> newTier;
    if (newTierParam)
    {
        bool ok = false;
        const auto number = newTierParam.value().toInt(&ok);
        if (!ok)
            throw APIError(APIErrorType::BadParams, tr("tier must be an integer"));
        if ((number < 0) || (number > 255))
            throw APIError(APIErrorType::BadParams, tr("tier must be between 0 and 255"));
        newTier = number;
    }

    const QUrl origTrackerUrl {origUrl};
    std::optional<QUrl> newTrackerUrl;
    if (newUrlParam)
    {
        const QUrl url = newUrlParam.value();
        if (!url.isValid())
            throw APIError(APIErrorType::BadParams, tr("New tracker URL is invalid"));
        if (url != origTrackerUrl)
            newTrackerUrl = url;
    }

    if (!newTrackerUrl && !newTier)
        return;

    const QList<BitTorrent::TrackerEntryStatus> currentTrackers = torrent->trackers();
    QList<BitTorrent::TrackerEntry> entries;
    entries.reserve(currentTrackers.size());

    bool match = false;
    for (const BitTorrent::TrackerEntryStatus &tracker : currentTrackers)
    {
        const QUrl trackerUrl {tracker.url};

        if (newTrackerUrl && (trackerUrl == newTrackerUrl))
            throw APIError(APIErrorType::Conflict, tr("New tracker URL already exists"));

        BitTorrent::TrackerEntry entry
        {
            .url = tracker.url,
            .tier = tracker.tier
        };

        if (trackerUrl == origTrackerUrl)
        {
            const bool isTrackerTierChanged = newTier && (tracker.tier != newTier);
            if (!newTrackerUrl && !isTrackerTierChanged)
                return;

            match = true;
            if (newTrackerUrl)
                entry.url = newTrackerUrl.value().toString();
            if (newTier)
                entry.tier = newTier.value();
        }
        entries.append(entry);
    }
    if (!match)
        throw APIError(APIErrorType::Conflict, tr("Tracker not found"));

    torrent->replaceTrackers(entries);
    torrent->forceReannounce();
}

void TorrentsController::removeTrackersAction()
{
    requireParams({u"hash"_s, u"urls"_s});

    QString hash = params()[u"hash"_s];
    if (hash == u"*"_s)
        hash = u"all"_s;
    const QStringList idStrings = hash.split(u'|', Qt::SkipEmptyParts);
    const QStringList urlsParam = params()[u"urls"_s].split(u'|', Qt::SkipEmptyParts);

    QStringList urls;
    urls.reserve(urlsParam.size());
    for (const QString &urlStr : urlsParam)
        urls << QUrl::fromPercentEncoding(urlStr.toLatin1());

    applyToTorrents(idStrings, [&urls](BitTorrent::Torrent *const torrent) { torrent->removeTrackers(urls); });
}

void TorrentsController::addPeersAction()
{
    requireParams({u"hashes"_s, u"peers"_s});

    const QStringList hashes = params()[u"hashes"_s].split(u'|');
    const QStringList peers = params()[u"peers"_s].split(u'|');

    QList<BitTorrent::PeerAddress> peerList;
    peerList.reserve(peers.size());
    for (const QString &peer : peers)
    {
        const BitTorrent::PeerAddress addr = BitTorrent::PeerAddress::parse(peer.trimmed());
        if (!addr.ip.isNull())
            peerList.append(addr);
    }

    if (peerList.isEmpty())
        throw APIError(APIErrorType::BadParams, tr("No valid peers were specified"));

    QJsonObject results;

    applyToTorrents(hashes, [peers, peerList, &results](BitTorrent::Torrent *const torrent)
    {
        const int peersAdded = std::ranges::count_if(peerList, [torrent](const BitTorrent::PeerAddress &peer)
        {
            return torrent->connectPeer(peer);
        });

        results[torrent->id().toString()] = QJsonObject
        {
            {u"added"_s, peersAdded},
            {u"failed"_s, (peers.size() - peersAdded)}
        };
    });

    setResult(results);
}

void TorrentsController::stopAction()
{
    requireParams({u"hashes"_s});

    const QStringList hashes = params()[u"hashes"_s].split(u'|');
    applyToTorrents(hashes, [](BitTorrent::Torrent *const torrent) { torrent->stop(); });

    setResult(QString());
}

void TorrentsController::startAction()
{
    requireParams({u"hashes"_s});

    const QStringList idStrings = params()[u"hashes"_s].split(u'|');
    applyToTorrents(idStrings, [](BitTorrent::Torrent *const torrent) { torrent->start(); });

    setResult(QString());
}

void TorrentsController::filePrioAction()
{
    requireParams({u"hash"_s, u"id"_s, u"priority"_s});

    const auto id = BitTorrent::TorrentID::fromString(params()[u"hash"_s]);
    const nonstd::expected<BitTorrent::DownloadPriority, QString> result = parseDownloadPriority(params()[u"priority"_s]);
    if (!result)
        throw APIError(APIErrorType::BadParams, result.error());

    const BitTorrent::DownloadPriority priority = result.value();

    BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->getTorrent(id);
    if (!torrent)
        throw APIError(APIErrorType::NotFound);
    if (!torrent->hasMetadata())
        throw APIError(APIErrorType::Conflict, tr("Torrent's metadata has not yet downloaded"));

    const int filesCount = torrent->filesCount();
    QList<BitTorrent::DownloadPriority> priorities = torrent->filePriorities();
    bool priorityChanged = false;
    for (const QString &fileID : params()[u"id"_s].split(u'|'))
    {
        bool ok = false;
        const int id = fileID.toInt(&ok);
        if (!ok)
            throw APIError(APIErrorType::BadParams, tr("File IDs must be integers"));
        if ((id < 0) || (id >= filesCount))
            throw APIError(APIErrorType::Conflict, tr("File ID is not valid"));

        if (priorities[id] != priority)
        {
            priorities[id] = priority;
            priorityChanged = true;
        }
    }

    if (priorityChanged)
        torrent->prioritizeFiles(priorities);

    setResult(QString());
}

void TorrentsController::uploadLimitAction()
{
    requireParams({u"hashes"_s});

    const QStringList idList {params()[u"hashes"_s].split(u'|')};
    QJsonObject map;
    for (const QString &id : idList)
    {
        int limit = -1;
        const BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->getTorrent(BitTorrent::TorrentID::fromString(id));
        if (torrent)
            limit = torrent->uploadLimit();
        map[id] = limit;
    }

    setResult(map);
}

void TorrentsController::downloadLimitAction()
{
    requireParams({u"hashes"_s});

    const QStringList idList {params()[u"hashes"_s].split(u'|')};
    QJsonObject map;
    for (const QString &id : idList)
    {
        int limit = -1;
        const BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->getTorrent(BitTorrent::TorrentID::fromString(id));
        if (torrent)
            limit = torrent->downloadLimit();
        map[id] = limit;
    }

    setResult(map);
}

void TorrentsController::setUploadLimitAction()
{
    requireParams({u"hashes"_s, u"limit"_s});

    qlonglong limit = params()[u"limit"_s].toLongLong();
    if (limit == 0)
        limit = -1;

    const QStringList hashes {params()[u"hashes"_s].split(u'|')};
    applyToTorrents(hashes, [limit](BitTorrent::Torrent *const torrent) { torrent->setUploadLimit(limit); });

    setResult(QString());
}

void TorrentsController::setDownloadLimitAction()
{
    requireParams({u"hashes"_s, u"limit"_s});

    qlonglong limit = params()[u"limit"_s].toLongLong();
    if (limit == 0)
        limit = -1;

    const QStringList hashes {params()[u"hashes"_s].split(u'|')};
    applyToTorrents(hashes, [limit](BitTorrent::Torrent *const torrent) { torrent->setDownloadLimit(limit); });

    setResult(QString());
}

void TorrentsController::setShareLimitsAction()
{
    requireParams({u"hashes"_s, u"ratioLimit"_s, u"seedingTimeLimit"_s, u"inactiveSeedingTimeLimit"_s, u"shareLimitAction"_s, u"shareLimitsMode"_s});

    const BitTorrent::ShareLimits shareLimits {
        .ratioLimit = params()[u"ratioLimit"_s].toDouble(),
        .seedingTimeLimit = params()[u"seedingTimeLimit"_s].toInt(),
        .inactiveSeedingTimeLimit = params()[u"inactiveSeedingTimeLimit"_s].toInt(),
        .mode = Utils::String::toEnum(params()[u"shareLimitsMode"_s], BitTorrent::ShareLimitsMode::Default),
        .action = Utils::String::toEnum(params()[u"shareLimitAction"_s], BitTorrent::ShareLimitAction::Default)
    };

    const QStringList hashes = params()[u"hashes"_s].split(u'|');

    applyToTorrents(hashes, [shareLimits](BitTorrent::Torrent *const torrent)
    {
        torrent->setShareLimits(shareLimits);
    });

    setResult(QString());
}

void TorrentsController::toggleSequentialDownloadAction()
{
    requireParams({u"hashes"_s});

    const QStringList hashes {params()[u"hashes"_s].split(u'|')};
    applyToTorrents(hashes, [](BitTorrent::Torrent *const torrent) { torrent->toggleSequentialDownload(); });

    setResult(QString());
}

void TorrentsController::toggleFirstLastPiecePrioAction()
{
    requireParams({u"hashes"_s});

    const QStringList hashes {params()[u"hashes"_s].split(u'|')};
    applyToTorrents(hashes, [](BitTorrent::Torrent *const torrent) { torrent->toggleFirstLastPiecePriority(); });

    setResult(QString());
}

void TorrentsController::setSuperSeedingAction()
{
    requireParams({u"hashes"_s, u"value"_s});

    const bool value {parseBool(params()[u"value"_s]).value_or(false)};
    const QStringList hashes {params()[u"hashes"_s].split(u'|')};
    applyToTorrents(hashes, [value](BitTorrent::Torrent *const torrent) { torrent->setSuperSeeding(value); });

    setResult(QString());
}

void TorrentsController::setForceStartAction()
{
    requireParams({u"hashes"_s, u"value"_s});

    const bool value {parseBool(params()[u"value"_s]).value_or(false)};
    const QStringList hashes {params()[u"hashes"_s].split(u'|')};
    applyToTorrents(hashes, [value](BitTorrent::Torrent *const torrent)
    {
        torrent->start(value ? BitTorrent::TorrentOperatingMode::Forced : BitTorrent::TorrentOperatingMode::AutoManaged);
    });

    setResult(QString());
}

void TorrentsController::deleteAction()
{
    requireParams({u"hashes"_s, u"deleteFiles"_s});

    const QStringList hashes {params()[u"hashes"_s].split(u'|')};
    const BitTorrent::TorrentRemoveOption deleteOption = parseBool(params()[u"deleteFiles"_s]).value_or(false)
            ? BitTorrent::TorrentRemoveOption::RemoveContent : BitTorrent::TorrentRemoveOption::KeepContent;
    applyToTorrents(hashes, [deleteOption](const BitTorrent::Torrent *torrent)
    {
        BitTorrent::Session::instance()->removeTorrent(torrent->id(), deleteOption);
    });

    setResult(QString());
}

void TorrentsController::increasePrioAction()
{
    requireParams({u"hashes"_s});

    if (!BitTorrent::Session::instance()->isQueueingSystemEnabled())
        throw APIError(APIErrorType::Conflict, tr("Torrent queueing must be enabled"));

    const QStringList hashes {params()[u"hashes"_s].split(u'|')};
    BitTorrent::Session::instance()->increaseTorrentsQueuePos(toTorrentIDs(hashes));

    setResult(QString());
}

void TorrentsController::decreasePrioAction()
{
    requireParams({u"hashes"_s});

    if (!BitTorrent::Session::instance()->isQueueingSystemEnabled())
        throw APIError(APIErrorType::Conflict, tr("Torrent queueing must be enabled"));

    const QStringList hashes {params()[u"hashes"_s].split(u'|')};
    BitTorrent::Session::instance()->decreaseTorrentsQueuePos(toTorrentIDs(hashes));

    setResult(QString());
}

void TorrentsController::topPrioAction()
{
    requireParams({u"hashes"_s});

    if (!BitTorrent::Session::instance()->isQueueingSystemEnabled())
        throw APIError(APIErrorType::Conflict, tr("Torrent queueing must be enabled"));

    const QStringList hashes {params()[u"hashes"_s].split(u'|')};
    BitTorrent::Session::instance()->topTorrentsQueuePos(toTorrentIDs(hashes));

    setResult(QString());
}

void TorrentsController::bottomPrioAction()
{
    requireParams({u"hashes"_s});

    if (!BitTorrent::Session::instance()->isQueueingSystemEnabled())
        throw APIError(APIErrorType::Conflict, tr("Torrent queueing must be enabled"));

    const QStringList hashes {params()[u"hashes"_s].split(u'|')};
    BitTorrent::Session::instance()->bottomTorrentsQueuePos(toTorrentIDs(hashes));

    setResult(QString());
}

void TorrentsController::setLocationAction()
{
    requireParams({u"hashes"_s, u"location"_s});

    const QStringList hashes {params()[u"hashes"_s].split(u'|')};
    const Path newLocation {params()[u"location"_s].trimmed()};

    if (newLocation.isEmpty())
        throw APIError(APIErrorType::BadParams, tr("Save path cannot be empty"));

    // try to create the location if it does not exist
    if (!Utils::Fs::mkpath(newLocation))
        throw APIError(APIErrorType::Conflict, tr("Cannot make save path"));

    applyToTorrents(hashes, [newLocation](BitTorrent::Torrent *const torrent)
    {
        LogMsg(tr("WebUI Set location: moving \"%1\", from \"%2\" to \"%3\"")
            .arg(torrent->name(), torrent->savePath().toString(), newLocation.toString()));
        torrent->setAutoTMMEnabled(false);
        torrent->setSavePath(newLocation);
    });

    setResult(QString());
}

void TorrentsController::setSavePathAction()
{
    requireParams({u"id"_s, u"path"_s});

    const QStringList ids {params()[u"id"_s].split(u'|')};
    const Path newPath {params()[u"path"_s]};

    if (newPath.isEmpty())
        throw APIError(APIErrorType::BadParams, tr("Save path cannot be empty"));

    // try to create the directory if it does not exist
    if (!Utils::Fs::mkpath(newPath))
        throw APIError(APIErrorType::Conflict, tr("Cannot create target directory"));

    // check permissions
    if (!Utils::Fs::isWritable(newPath))
        throw APIError(APIErrorType::AccessDenied, tr("Cannot write to directory"));

    applyToTorrents(ids, [&newPath](BitTorrent::Torrent *const torrent)
    {
        if (!torrent->isAutoTMMEnabled())
            torrent->setSavePath(newPath);
    });

    setResult(QString());
}

void TorrentsController::setDownloadPathAction()
{
    requireParams({u"id"_s, u"path"_s});

    const QStringList ids {params()[u"id"_s].split(u'|')};
    const Path newPath {params()[u"path"_s]};

    if (!newPath.isEmpty())
    {
        // try to create the directory if it does not exist
        if (!Utils::Fs::mkpath(newPath))
            throw APIError(APIErrorType::Conflict, tr("Cannot create target directory"));

        // check permissions
        if (!Utils::Fs::isWritable(newPath))
            throw APIError(APIErrorType::AccessDenied, tr("Cannot write to directory"));
    }

    applyToTorrents(ids, [&newPath](BitTorrent::Torrent *const torrent)
    {
        if (!torrent->isAutoTMMEnabled())
            torrent->setDownloadPath(newPath);
    });

    setResult(QString());
}

void TorrentsController::renameAction()
{
    requireParams({u"hash"_s, u"name"_s});

    const auto id = BitTorrent::TorrentID::fromString(params()[u"hash"_s]);
    QString name = params()[u"name"_s].trimmed();

    if (name.isEmpty())
        throw APIError(APIErrorType::Conflict, tr("Incorrect torrent name"));

    BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->getTorrent(id);
    if (!torrent)
        throw APIError(APIErrorType::NotFound);

    name.replace(QRegularExpression(u"\r?\n|\r"_s), u" "_s);
    torrent->setName(name);

    setResult(QString());
}

void TorrentsController::setCommentAction()
{
    requireParams({u"hashes"_s, u"comment"_s});

    const QStringList hashes {params()[u"hashes"_s].split(u'|')};
    const QString comment = params()[u"comment"_s].trimmed();

    applyToTorrents(hashes, [&comment](BitTorrent::Torrent *const torrent)
    {
        torrent->setComment(comment);
    });
}

void TorrentsController::setAutoManagementAction()
{
    requireParams({u"hashes"_s, u"enable"_s});

    const QStringList hashes {params()[u"hashes"_s].split(u'|')};
    const bool isEnabled {parseBool(params()[u"enable"_s]).value_or(false)};

    applyToTorrents(hashes, [isEnabled](BitTorrent::Torrent *const torrent)
    {
        torrent->setAutoTMMEnabled(isEnabled);
    });

    setResult(QString());
}

void TorrentsController::recheckAction()
{
    requireParams({u"hashes"_s});

    const QStringList hashes {params()[u"hashes"_s].split(u'|')};
    applyToTorrents(hashes, [](BitTorrent::Torrent *const torrent) { torrent->forceRecheck(); });

    setResult(QString());
}

void TorrentsController::reannounceAction()
{
    requireParams({u"hashes"_s});

    const QStringList hashes {params()[u"hashes"_s].split(u'|')};
    const QStringList urlsParam {params()[u"urls"_s].split(u'|', Qt::SkipEmptyParts)};

    QSet<QString> urls;
    urls.reserve(urlsParam.size());
    for (const QString &urlStr : urlsParam)
        urls << QUrl::fromPercentEncoding(urlStr.toLatin1());

    applyToTorrents(hashes, [&urls](BitTorrent::Torrent *const torrent)
    {
        if (urls.isEmpty())
        {
            torrent->forceReannounce();
            torrent->forceDHTAnnounce();
        }
        else
        {
            const QList<BitTorrent::TrackerEntryStatus> &trackers = torrent->trackers();
            for (qsizetype i = 0; i < trackers.size(); ++i)
            {
                const BitTorrent::TrackerEntryStatus &status = trackers.at(i);
                if (urls.contains(status.url))
                    torrent->forceReannounce(i);
            }
        }
    });

    setResult(QString());
}

void TorrentsController::setCategoryAction()
{
    requireParams({u"hashes"_s, u"category"_s});

    const QStringList hashes {params()[u"hashes"_s].split(u'|')};
    const QString category {params()[u"category"_s]};

    applyToTorrents(hashes, [category](BitTorrent::Torrent *const torrent)
    {
        if (!torrent->setCategory(category))
            throw APIError(APIErrorType::Conflict, tr("Incorrect category name"));
    });

    setResult(QString());
}

void TorrentsController::createCategoryAction()
{
    requireParams({PARAM_CATEGORY});

    const QString category = params()[PARAM_CATEGORY];
    if (category.isEmpty())
        throw APIError(APIErrorType::BadParams, tr("Category cannot be empty"));

    if (!BitTorrent::Session::isValidCategoryName(category))
        throw APIError(APIErrorType::Conflict, tr("Incorrect category name"));

    BitTorrent::CategoryOptions categoryOptions;

    const Path savePath {params()[PARAM_SAVE_PATH]};
    categoryOptions.savePath = savePath;

    const std::optional<QString> useDownloadPathParam = Utils::Dict::get(params(), PARAM_DOWNLOAD_PATH_ENABLED);
    if (useDownloadPathParam && !useDownloadPathParam->isEmpty())
    {
        if (const std::optional<bool> useDownloadPath = parseBool(*useDownloadPathParam))
        {
            const Path downloadPath {params()[PARAM_DOWNLOAD_PATH]};
            categoryOptions.downloadPath = {*useDownloadPath, downloadPath};
        }
        else
        {
            throw APIError(APIErrorType::BadParams, tr("'%1' parameter has invalid value").arg(PARAM_DOWNLOAD_PATH_ENABLED));
        }
    }

    applyShareLimitsParams(categoryOptions.shareLimits, params());

    if (!BitTorrent::Session::instance()->addCategory(category, categoryOptions))
        throw APIError(APIErrorType::Conflict, tr("Unable to create category"));

    setResult(QString());
}

void TorrentsController::editCategoryAction()
{
    requireParams({PARAM_CATEGORY});

    const QString category = params()[PARAM_CATEGORY];
    if (category.isEmpty())
        throw APIError(APIErrorType::BadParams, tr("Category cannot be empty"));

    BitTorrent::CategoryOptions categoryOptions = BitTorrent::Session::instance()->categoryOptions(category);

    if (const std::optional<QString> savePathParam = Utils::Dict::get(params(), PARAM_SAVE_PATH))
        categoryOptions.savePath = Path(*savePathParam);

    const std::optional<QString> useDownloadPathParam = Utils::Dict::get(params(), PARAM_DOWNLOAD_PATH_ENABLED);
    if (useDownloadPathParam)
    {
        if (useDownloadPathParam->isEmpty())
        {
            categoryOptions.downloadPath = std::nullopt;
        }
        else if (const std::optional<bool> useDownloadPath = parseBool(*useDownloadPathParam))
        {
            const Path downloadPath {params()[PARAM_DOWNLOAD_PATH]};
            categoryOptions.downloadPath = {*useDownloadPath, downloadPath};
        }
        else
        {
            throw APIError(APIErrorType::BadParams, tr("'%1' parameter has invalid value").arg(PARAM_DOWNLOAD_PATH_ENABLED));
        }
    }

    applyShareLimitsParams(categoryOptions.shareLimits, params());

    if (!BitTorrent::Session::instance()->setCategoryOptions(category, categoryOptions))
        throw APIError(APIErrorType::NotFound, tr("Category does not exist"));

    setResult(QString());
}

void TorrentsController::removeCategoriesAction()
{
    requireParams({u"categories"_s});

    const QStringList categories {params()[u"categories"_s].split(u'\n')};
    for (const QString &category : categories)
        BitTorrent::Session::instance()->removeCategory(category);

    setResult(QString());
}

void TorrentsController::categoriesAction()
{
    const auto *session = BitTorrent::Session::instance();

    QJsonObject categories;
    const QStringList categoriesList = session->categories();
    for (const auto &categoryName : categoriesList)
    {
        const BitTorrent::CategoryOptions categoryOptions = session->categoryOptions(categoryName);
        QJsonObject category = categoryOptions.toJSON();
        // adjust it to be compatible with existing WebAPI
        category[u"savePath"_s] = category.take(u"save_path"_s);
        category.insert(u"name"_s, categoryName);
        categories[categoryName] = category;
    }

    setResult(categories);
}

void TorrentsController::addTagsAction()
{
    requireParams({u"hashes"_s, u"tags"_s});

    const QStringList hashes {params()[u"hashes"_s].split(u'|')};
    const QStringList tags {params()[u"tags"_s].split(u',', Qt::SkipEmptyParts)};

    for (const QString &tagStr : tags)
    {
        applyToTorrents(hashes, [&tagStr](BitTorrent::Torrent *const torrent)
        {
            torrent->addTag(Tag(tagStr));
        });
    }

    setResult(QString());
}

void TorrentsController::setTagsAction()
{
    requireParams({u"hashes"_s, u"tags"_s});

    const QStringList hashes {params()[u"hashes"_s].split(u'|', Qt::SkipEmptyParts)};
    const QStringList tags {params()[u"tags"_s].split(u',', Qt::SkipEmptyParts)};

    const TagSet newTags {tags.begin(), tags.end()};
    applyToTorrents(hashes, [&newTags](BitTorrent::Torrent *const torrent)
    {
        TagSet tmpTags {newTags};
        for (const Tag &tag : asConst(torrent->tags()))
        {
            if (tmpTags.erase(tag) == 0)
                torrent->removeTag(tag);
        }
        for (const Tag &tag : tmpTags)
            torrent->addTag(tag);
    });
}

void TorrentsController::removeTagsAction()
{
    requireParams({u"hashes"_s});

    const QStringList hashes {params()[u"hashes"_s].split(u'|')};
    const QStringList tags {params()[u"tags"_s].split(u',', Qt::SkipEmptyParts)};

    for (const QString &tagStr : tags)
    {
        applyToTorrents(hashes, [&tagStr](BitTorrent::Torrent *const torrent)
        {
            torrent->removeTag(Tag(tagStr));
        });
    }

    if (tags.isEmpty())
    {
        applyToTorrents(hashes, [](BitTorrent::Torrent *const torrent)
        {
            torrent->clearTags();
        });
    }

    setResult(QString());
}

void TorrentsController::createTagsAction()
{
    requireParams({u"tags"_s});

    const QStringList tags {params()[u"tags"_s].split(u',', Qt::SkipEmptyParts)};

    for (const QString &tagStr : tags)
        BitTorrent::Session::instance()->addTag(Tag(tagStr));

    setResult(QString());
}

void TorrentsController::deleteTagsAction()
{
    requireParams({u"tags"_s});

    const QStringList tags {params()[u"tags"_s].split(u',', Qt::SkipEmptyParts)};
    for (const QString &tagStr : tags)
        BitTorrent::Session::instance()->removeTag(Tag(tagStr));

    setResult(QString());
}

void TorrentsController::tagsAction()
{
    QJsonArray result;
    for (const Tag &tag : asConst(BitTorrent::Session::instance()->tags()))
        result << tag.toString();
    setResult(result);
}

void TorrentsController::renameFileAction()
{
    requireParams({u"hash"_s, u"oldPath"_s, u"newPath"_s});

    const QString newFileName = QFileInfo(params()[u"newPath"_s]).fileName();
    if (!Utils::Fs::isValidFileName(newFileName))
        throw APIError(APIErrorType::Conflict, tr("File name has invalid characters"));

    const auto id = BitTorrent::TorrentID::fromString(params()[u"hash"_s]);
    BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->getTorrent(id);
    if (!torrent)
        throw APIError(APIErrorType::NotFound);

    const Path oldPath {params()[u"oldPath"_s]};
    const Path newPath {params()[u"newPath"_s]};

    try
    {
        torrent->renameFile(oldPath, newPath);
    }
    catch (const RuntimeError &error)
    {
        throw APIError(APIErrorType::Conflict, error.message());
    }

    setResult(QString());
}

void TorrentsController::renameFolderAction()
{
    requireParams({u"hash"_s, u"oldPath"_s, u"newPath"_s});

    const QString newFolderName = QFileInfo(params()[u"newPath"_s]).fileName();
    if (!Utils::Fs::isValidFileName(newFolderName))
        throw APIError(APIErrorType::Conflict, tr("Folder name has invalid characters"));

    const auto id = BitTorrent::TorrentID::fromString(params()[u"hash"_s]);
    BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->getTorrent(id);
    if (!torrent)
        throw APIError(APIErrorType::NotFound);

    const Path oldPath {params()[u"oldPath"_s]};
    const Path newPath {params()[u"newPath"_s]};

    try
    {
        torrent->renameFolder(oldPath, newPath);
    }
    catch (const RuntimeError &error)
    {
        throw APIError(APIErrorType::Conflict, error.message());
    }

    setResult(QString());
}

void TorrentsController::exportAction()
{
    requireParams({u"hash"_s});

    const auto id = BitTorrent::TorrentID::fromString(params()[u"hash"_s]);
    const BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->getTorrent(id);
    if (!torrent)
        throw APIError(APIErrorType::NotFound);

    const nonstd::expected<QByteArray, QString> result = torrent->exportToBuffer();
    if (!result)
        throw APIError(APIErrorType::Conflict, tr("Unable to export torrent file. Error: %1").arg(result.error()));

    QString filename = Utils::Fs::toValidFileName(torrent->name(), {});
    if (filename.isEmpty())
        filename = id.toString();
    filename += u".torrent";

    setResult(result.value(), u"application/x-bittorrent"_s, filename);
}

void TorrentsController::SSLParametersAction()
{
    requireParams({u"hash"_s});

    const auto id = BitTorrent::TorrentID::fromString(params()[u"hash"_s]);
    const BitTorrent::Torrent *torrent = BitTorrent::Session::instance()->getTorrent(id);
    if (!torrent)
        throw APIError(APIErrorType::NotFound);

    const BitTorrent::SSLParameters sslParams = torrent->getSSLParameters();
    const QJsonObject ret
    {
        {KEY_PROP_SSL_CERTIFICATE, QString::fromLatin1(sslParams.certificate.toPem())},
        {KEY_PROP_SSL_PRIVATEKEY, QString::fromLatin1(sslParams.privateKey.toPem())},
        {KEY_PROP_SSL_DHPARAMS, QString::fromLatin1(sslParams.dhParams)}
    };
    setResult(ret);
}

void TorrentsController::setSSLParametersAction()
{
    requireParams({u"hash"_s, KEY_PROP_SSL_CERTIFICATE, KEY_PROP_SSL_PRIVATEKEY, KEY_PROP_SSL_DHPARAMS});

    const auto id = BitTorrent::TorrentID::fromString(params()[u"hash"_s]);
    BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->getTorrent(id);
    if (!torrent)
        throw APIError(APIErrorType::NotFound);

    const BitTorrent::SSLParameters sslParams
    {
        .certificate = QSslCertificate(params()[KEY_PROP_SSL_CERTIFICATE].toLatin1()),
        .privateKey = Utils::SSLKey::load(params()[KEY_PROP_SSL_PRIVATEKEY].toLatin1()),
        .dhParams = params()[KEY_PROP_SSL_DHPARAMS].toLatin1()
    };
    if (!sslParams.isValid())
        throw APIError(APIErrorType::BadData);

    torrent->setSSLParameters(sslParams);

    setResult(QString());
}

void TorrentsController::fetchMetadataAction()
{
    requireParams({u"source"_s});

    const QString sourceParam = params()[u"source"_s].trimmed();
    // must provide some value to parse
    if (sourceParam.isEmpty())
        throw APIError(APIErrorType::BadParams, tr("Must specify URI or hash"));

    const QString downloaderParam = params()[u"downloader"_s];
    if (!downloaderParam.isEmpty() && !SearchPluginManager::instance()->allPlugins().contains(downloaderParam))
        throw APIError(APIErrorType::BadParams, tr("downloader must be a valid search plugin"));

    const QString source = sourceParam;
    const auto sourceTorrentDescr = BitTorrent::TorrentDescriptor::parse(source);

    const BitTorrent::InfoHash infoHash = sourceTorrentDescr ? sourceTorrentDescr.value().infoHash() : m_torrentSourceCache.value(source);
    const BitTorrent::TorrentID torrentID = infoHash.toTorrentID();
    if (infoHash.isValid())
    {
        // check metadata cache
        if (const BitTorrent::TorrentDescriptor &torrentDescr = m_torrentMetadataCache.value(torrentID);
                torrentDescr.info().has_value())
        {
            setResult(serializeTorrentInfo(torrentDescr));
        }
        // check transfer list
        else if (const BitTorrent::Torrent *const torrent = BitTorrent::Session::instance()->findTorrent(infoHash);
                torrent && torrent->info().isValid())
        {
            setResult(serializeTorrentInfo(*torrent));
        }
        // check request cache
        else if (BitTorrent::Session::instance()->isKnownTorrent(infoHash))
        {
            setResult(serializeInfoHash(infoHash));
            setStatus(APIStatus::Async);
        }
        // request torrent's metadata
        else
        {
            if (!BitTorrent::Session::instance()->downloadMetadata(sourceTorrentDescr.value())) [[unlikely]]
                throw APIError(APIErrorType::BadParams, tr("Unable to download metadata for '%1'").arg(torrentID.toString()));

            m_torrentMetadataCache.insert(torrentID, sourceTorrentDescr.value());

            setResult(serializeInfoHash(infoHash));
            setStatus(APIStatus::Async);
        }
    }
    // http(s) url
    else if (Net::DownloadManager::hasSupportedScheme(source))
    {
        if (m_invalidTorrentSource.contains(source))
        {
            throw APIError(APIErrorType::BadData, tr("'%1' is not a valid torrent file.").arg(source));
        }

        if (!m_requestedTorrentSource.contains(source))
        {
            if (!downloaderParam.isEmpty())
            {
                SearchDownloadHandler *downloadHandler = SearchPluginManager::instance()->downloadTorrent(downloaderParam, source);
                connect(downloadHandler, &SearchDownloadHandler::downloadFinished
                        , this, [this, source](const QString &data)
                {
                    onSearchPluginTorrentDownloaded(source, data);
                });
                connect(downloadHandler, &SearchDownloadHandler::downloadFinished, downloadHandler, &SearchDownloadHandler::deleteLater);
            }
            else
            {
                const auto *pref = Preferences::instance();
                Net::DownloadManager::instance()->download(Net::DownloadRequest(source).limit(pref->getTorrentFileSizeLimit())
                        , pref->useProxyForGeneralPurposes(), this, &TorrentsController::onDownloadFinished);

            }
            m_requestedTorrentSource.insert(source);
        }
        else
        {
            // asking again takes back an earlier cancel
            m_cancelledTorrentSource.remove(source);
        }

        setResult(QJsonObject {});
        setStatus(APIStatus::Async);
    }
    else
    {
        throw APIError(APIErrorType::BadParams, tr("Unable to parse '%1'").arg(source));
    }
}

void TorrentsController::cancelFetchMetadataAction()
{
    requireParams({u"source"_s});

    const QString sourceParam = params()[u"source"_s].trimmed();
    if (sourceParam.isEmpty())
        throw APIError(APIErrorType::BadParams, tr("Must specify URI or hash"));

    const QString source = QUrl::fromPercentEncoding(sourceParam.toLatin1());

    // a URL still being downloaded: its result is dropped when it arrives
    if (m_requestedTorrentSource.contains(source))
    {
        if (m_cancelledTorrentSource.contains(source))
            throw APIError(APIErrorType::NotFound);

        m_cancelledTorrentSource.insert(source);
        return;
    }

    BitTorrent::InfoHash infoHash;
    if (const auto iter = m_torrentSourceCache.constFind(source); iter != m_torrentSourceCache.constEnd())
        infoHash = iter.value();
    else if (const auto sourceTorrentDescr = BitTorrent::TorrentDescriptor::parse(source))
        infoHash = sourceTorrentDescr.value().infoHash();

    if (!infoHash.isValid())
        throw APIError(APIErrorType::NotFound);

    const BitTorrent::TorrentID torrentID = infoHash.toTorrentID();
    const bool isCancelled = BitTorrent::Session::instance()->cancelDownloadMetadata(torrentID);
    const bool isCached = m_torrentMetadataCache.remove(torrentID);
    m_torrentSourceCache.remove(source);

    if (!isCancelled && !isCached)
        throw APIError(APIErrorType::NotFound);
}

void TorrentsController::parseMetadataAction()
{
    const DataList &uploadedTorrents = data();
    // must provide some value to parse
    if (uploadedTorrents.isEmpty())
        throw APIError(APIErrorType::BadParams, tr("Must specify torrent file(s)"));

    QJsonArray result;
    for (const Http::UploadedFile &torrent : uploadedTorrents)
    {
        if (const auto loadResult = BitTorrent::TorrentDescriptor::load(torrent.data))
        {
            const BitTorrent::TorrentDescriptor &torrentDescr = loadResult.value();
            m_torrentMetadataCache.insert(torrentDescr.infoHash().toTorrentID(), torrentDescr);
            result.append(serializeTorrentInfo(torrentDescr));
        }
        else
        {
            throw APIError(APIErrorType::BadData, tr("'%1' is not a valid torrent file.").arg(torrent.filename));
        }
    }

    setResult(result);
}

void TorrentsController::saveMetadataAction()
{
    requireParams({u"source"_s});

    const QString sourceParam = params()[u"source"_s].trimmed();
    if (sourceParam.isEmpty())
        throw APIError(APIErrorType::BadParams, tr("Must specify URI or hash"));

    const QString source = sourceParam;

    BitTorrent::InfoHash infoHash;
    if (const auto iter = m_torrentSourceCache.constFind(source); iter != m_torrentSourceCache.constEnd())
        infoHash = iter.value();
    else if (const auto sourceTorrentDescr = BitTorrent::TorrentDescriptor::parse(source))
        infoHash = sourceTorrentDescr.value().infoHash();

    if (!infoHash.isValid())
        throw APIError(APIErrorType::NotFound);

    const BitTorrent::TorrentID torrentID = infoHash.toTorrentID();
    const BitTorrent::TorrentDescriptor &torrentDescr = m_torrentMetadataCache.value(torrentID);
    if (!torrentDescr.info().has_value())
        throw APIError(APIErrorType::Conflict, tr("Metadata is not yet available"));

    const nonstd::expected<QByteArray, QString> result = torrentDescr.saveToBuffer();
    if (!result)
        throw APIError(APIErrorType::Conflict, tr("Unable to export torrent metadata. Error: %1").arg(result.error()));

    setResult(result.value(), u"application/x-bittorrent"_s, (torrentID.toString() + u".torrent"));
}

void TorrentsController::downloadFileAction()
{
    requireParams({u"hash"_s, u"file"_s});

    const auto id = BitTorrent::TorrentID::fromString(params()[u"hash"_s]);
    const BitTorrent::Torrent *torrent = BitTorrent::Session::instance()->getTorrent(id);
    if (!torrent)
        throw APIError(APIErrorType::NotFound, tr("Torrent not found"));

    if (!torrent->hasMetadata())
        throw APIError(APIErrorType::Conflict, tr("Torrent metadata not available"));

    const int filesCount = torrent->filesCount();
    const QString fileParam = params()[u"file"_s];
    bool ok = false;
    int fileIndex = fileParam.toInt(&ok);
    if (ok)
    {
        if (fileIndex < 0)
            throw APIError(APIErrorType::Conflict, tr("\"%1\" is not a valid file index").arg(fileParam));

        if (fileIndex >= filesCount)
            throw APIError(APIErrorType::Conflict, tr("File index %1 is out of bounds").arg(fileIndex));
    }
    else
    {
        const Path filePath {fileParam};
        fileIndex = -1;
        for (int i = 0; i < filesCount; ++i)
        {
            if (torrent->filePath(i) == filePath)
            {
                fileIndex = i;
                break;
            }
        }

        if (fileIndex < 0)
            throw APIError(APIErrorType::Conflict, tr("\"%1\" is not a valid file path").arg(fileParam));
    }

    if (const QList<qreal> progress = torrent->filesProgress(); progress[fileIndex] < 1)
        throw APIError(APIErrorType::Conflict, tr("File not fully downloaded"));

    const Path filePath = torrent->actualStorageLocation() / torrent->actualFilePath(fileIndex);
    setResult(filePath);
}

void TorrentsController::onDownloadFinished(const Net::DownloadResult &result)
{
    const QString source = result.url;
    m_requestedTorrentSource.remove(source);
    if (m_cancelledTorrentSource.remove(source))
        return;

    switch (result.status)
    {
    case Net::DownloadStatus::Success:
        // use the info directly from the .torrent file
        cacheTorrentFile(source, result.data);
        break;

    case Net::DownloadStatus::RedirectedToMagnet:
        if (const auto parseResult = BitTorrent::TorrentDescriptor::parse(result.magnetURI))
        {
            cacheMagnetURI(source, parseResult.value());
        }
        else
        {
            LogMsg(tr("Parse magnet URI failed. URI: \"%1\". Error: \"%2\".").arg(result.magnetURI, parseResult.error()), Log::WARNING);
            m_torrentSourceCache.remove(source);
        }
        break;

    default:
        break;
    }
}

void TorrentsController::onMetadataDownloaded(const BitTorrent::TorrentInfo &info)
{
    Q_ASSERT(info.isValid());
    if (!info.isValid()) [[unlikely]]
        return;

    if (auto iter = m_torrentMetadataCache.find(info.infoHash().toTorrentID()); iter != m_torrentMetadataCache.end())
    {
        iter.value().setTorrentInfo(info);
    }
    else if (info.infoHash().isHybrid())
    {
        // hybrid torrents use the v2 hash for their torrentID, but the torrent may have previously been stored
        // in m_torrentMetadataCache using the v1 hash, before the v2 hash was known/available
        const BitTorrent::TorrentID v1TorrentID = BitTorrent::TorrentID::fromSHA1Hash(info.infoHash().v1());
        if (auto iter = m_torrentMetadataCache.find(v1TorrentID); iter != m_torrentMetadataCache.end())
            iter.value().setTorrentInfo(info);
    }
}

void TorrentsController::onSearchPluginTorrentDownloaded(const QString &source, const QString &data)
{
    m_requestedTorrentSource.remove(source);
    if (m_cancelledTorrentSource.remove(source))
        return;

    // magnet URI
    if (const auto parseResult = BitTorrent::TorrentDescriptor::parse(data))
    {
        cacheMagnetURI(source, parseResult.value());
    }
    // path to .torrent file
    else if (const auto readResult = Utils::IO::readFile(Path(data), Preferences::instance()->getTorrentFileSizeLimit()))
    {
        cacheTorrentFile(source, readResult.value());
    }
    else
    {
        LogMsg(tr("Reading downloaded torrent data failed. Data: \"%1\". Error: \"%2\".").arg(data, readResult.error().message), Log::WARNING);
        m_torrentSourceCache.remove(source);
    }
}

void TorrentsController::cacheTorrentFile(const QString &source, const QByteArray &data)
{
    if (const auto loadResult = BitTorrent::TorrentDescriptor::load(data))
    {
        const BitTorrent::TorrentDescriptor &torrentDescr = loadResult.value();
        const BitTorrent::InfoHash infoHash = torrentDescr.infoHash();
        m_torrentSourceCache.insert(source, infoHash);
        m_torrentMetadataCache.insert(infoHash.toTorrentID(), torrentDescr);
        m_invalidTorrentSource.remove(source);
    }
    else
    {
        LogMsg(tr("Parse torrent failed. URL: \"%1\". Error: \"%2\".").arg(source, loadResult.error()), Log::WARNING);
        m_invalidTorrentSource.insert(source);
        m_torrentSourceCache.remove(source);
    }
}

void TorrentsController::cacheMagnetURI(const QString &source, const BitTorrent::TorrentDescriptor &torrentDescr)
{
    const BitTorrent::InfoHash infoHash = torrentDescr.infoHash();
    const BitTorrent::TorrentID torrentID = infoHash.toTorrentID();
    m_torrentSourceCache.insert(source, infoHash);

    if (!m_torrentMetadataCache.contains(torrentID) && !BitTorrent::Session::instance()->isKnownTorrent(infoHash))
    {
        if (BitTorrent::Session::instance()->downloadMetadata(torrentDescr))
            m_torrentMetadataCache.insert(torrentID, torrentDescr);
    }
}
