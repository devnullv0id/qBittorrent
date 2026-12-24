/*
 * Bittorrent Client using Qt and libtorrent.
 * Copyright (C) 2018-2025  Vladimir Golovnev <glassez@yandex.ru>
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

#include "serialize_torrent.h"

#include <QDateTime>
#include <QList>

#include "base/bittorrent/infohash.h"
#include "base/bittorrent/torrent.h"
#include "base/bittorrent/trackerentrystatus.h"
#include "base/path.h"
#include "base/tagset.h"
#include "base/utils/datetime.h"
#include "base/utils/string.h"

namespace
{
    QString torrentStateToString(const BitTorrent::TorrentState state)
    {
        switch (state)
        {
        case BitTorrent::TorrentState::Error:
            return u"error"_s;
        case BitTorrent::TorrentState::MissingFiles:
            return u"missingFiles"_s;
        case BitTorrent::TorrentState::Uploading:
            return u"uploading"_s;
        case BitTorrent::TorrentState::StoppedUploading:
            return u"stoppedUP"_s;
        case BitTorrent::TorrentState::QueuedUploading:
            return u"queuedUP"_s;
        case BitTorrent::TorrentState::StalledUploading:
            return u"stalledUP"_s;
        case BitTorrent::TorrentState::CheckingUploading:
            return u"checkingUP"_s;
        case BitTorrent::TorrentState::ForcedUploading:
            return u"forcedUP"_s;
        case BitTorrent::TorrentState::Downloading:
            return u"downloading"_s;
        case BitTorrent::TorrentState::DownloadingMetadata:
            return u"metaDL"_s;
        case BitTorrent::TorrentState::ForcedDownloadingMetadata:
            return u"forcedMetaDL"_s;
        case BitTorrent::TorrentState::StoppedDownloading:
            return u"stoppedDL"_s;
        case BitTorrent::TorrentState::QueuedDownloading:
            return u"queuedDL"_s;
        case BitTorrent::TorrentState::StalledDownloading:
            return u"stalledDL"_s;
        case BitTorrent::TorrentState::CheckingDownloading:
            return u"checkingDL"_s;
        case BitTorrent::TorrentState::ForcedDownloading:
            return u"forcedDL"_s;
        case BitTorrent::TorrentState::CheckingResumeData:
            return u"checkingResumeData"_s;
        case BitTorrent::TorrentState::Moving:
            return u"moving"_s;
        default:
            return u"unknown"_s;
        }
    }
}

QVariantMap serialize(const BitTorrent::Torrent &torrent, const QSet<QString> &fields)
{
    const auto adjustQueuePosition = [](const int position) -> int
    {
        return (position < 0) ? 0 : (position + 1);
    };

    const auto adjustRatio = [](const qreal ratio) -> qreal
    {
        return (ratio >= BitTorrent::Torrent::MAX_RATIO) ? -1 : ratio;
    };

    const auto getLastActivityTime = [&torrent]() -> qlonglong
    {
        const qlonglong timeSinceActivity = torrent.timeSinceActivity();
        return (timeSinceActivity < 0)
            ? Utils::DateTime::toSecsSinceEpoch(torrent.addedTime())
            : (QDateTime::currentSecsSinceEpoch() - timeSinceActivity);
    };

    const bool hasMetadata = torrent.hasMetadata();
    const BitTorrent::ShareLimits &shareLimits = torrent.shareLimits();
    const BitTorrent::ShareLimits effectiveShareLimits = torrent.effectiveShareLimits();

    QVariantMap result;
    const auto add = [&fields, &result](const QString &key, const auto &getValue)
    {
        if (fields.isEmpty() || fields.contains(key))
            result.insert(key, getValue());
    };

    add(KEY_TORRENT_ID, [&] { return torrent.id().toString(); });
    add(KEY_TORRENT_INFOHASHV1, [&] { return torrent.infoHash().v1().toString(); });
    add(KEY_TORRENT_INFOHASHV2, [&] { return torrent.infoHash().v2().toString(); });
    add(KEY_TORRENT_NAME, [&] { return torrent.name(); });

    add(KEY_TORRENT_HAS_METADATA, [&] { return hasMetadata; });
    add(KEY_TORRENT_CREATED_BY, [&] { return torrent.creator(); });
    add(KEY_TORRENT_CREATION_DATE, [&] { return Utils::DateTime::toSecsSinceEpoch(torrent.creationDate()); });
    add(KEY_TORRENT_PRIVATE, [&] { return (hasMetadata ? torrent.isPrivate() : QVariant()); });
    add(KEY_TORRENT_TOTAL_SIZE, [&] { return torrent.totalSize(); });
    add(KEY_TORRENT_PIECES_NUM, [&] { return torrent.piecesCount(); });
    add(KEY_TORRENT_PIECE_SIZE, [&] { return torrent.pieceLength(); });

    add(KEY_TORRENT_MAGNET_URI, [&] { return torrent.createMagnetURI(); });
    add(KEY_TORRENT_SIZE, [&] { return torrent.wantedSize(); });
    add(KEY_TORRENT_PROGRESS, [&] { return torrent.progress(); });
    add(KEY_TORRENT_TOTAL_WASTED, [&] { return torrent.wastedSize(); });
    add(KEY_TORRENT_PIECES_HAVE, [&] { return torrent.piecesHave(); });
    add(KEY_TORRENT_DLSPEED, [&] { return torrent.downloadPayloadRate(); });
    add(KEY_TORRENT_UPSPEED, [&] { return torrent.uploadPayloadRate(); });
    add(KEY_TORRENT_QUEUE_POSITION, [&] { return adjustQueuePosition(torrent.queuePosition()); });
    add(KEY_TORRENT_SEEDS, [&] { return torrent.seedsCount(); });
    add(KEY_TORRENT_NUM_COMPLETE, [&] { return torrent.totalSeedsCount(); });
    add(KEY_TORRENT_LEECHS, [&] { return torrent.leechsCount(); });
    add(KEY_TORRENT_NUM_INCOMPLETE, [&] { return torrent.totalLeechersCount(); });

    add(KEY_TORRENT_STATE, [&] { return torrentStateToString(torrent.state()); });
    add(KEY_TORRENT_ERROR, [&] { return torrent.error(); });
    add(KEY_TORRENT_ETA, [&] { return torrent.eta(); });
    add(KEY_TORRENT_SEQUENTIAL_DOWNLOAD, [&] { return torrent.isSequentialDownload(); });
    add(KEY_TORRENT_FIRST_LAST_PIECE_PRIO, [&] { return torrent.hasFirstLastPiecePriority(); });

    add(KEY_TORRENT_CATEGORY, [&] { return torrent.category(); });
    add(KEY_TORRENT_TAGS, [&] { return Utils::String::joinIntoString(torrent.tags(), u", "_s); });
    add(KEY_TORRENT_SUPER_SEEDING, [&] { return torrent.superSeeding(); });
    add(KEY_TORRENT_FORCE_START, [&] { return torrent.isForced(); });
    add(KEY_TORRENT_SAVE_PATH, [&] { return torrent.savePath().toString(); });
    add(KEY_TORRENT_DOWNLOAD_PATH, [&] { return torrent.downloadPath().toString(); });
    add(KEY_TORRENT_CONTENT_PATH, [&] { return torrent.contentPath().toString(); });
    add(KEY_TORRENT_ROOT_PATH, [&] { return torrent.rootPath().toString(); });
    add(KEY_TORRENT_ADDED_ON, [&] { return Utils::DateTime::toSecsSinceEpoch(torrent.addedTime()); });
    add(KEY_TORRENT_COMPLETION_ON, [&] { return Utils::DateTime::toSecsSinceEpoch(torrent.completedTime()); });
    add(KEY_TORRENT_TRACKER, [&] { return torrent.currentTracker(); });
    add(KEY_TORRENT_TRACKERS_COUNT, [&] { return torrent.trackers().size(); });
    add(KEY_TORRENT_DL_LIMIT, [&] { return torrent.downloadLimit(); });
    add(KEY_TORRENT_UP_LIMIT, [&] { return torrent.uploadLimit(); });
    add(KEY_TORRENT_AMOUNT_DOWNLOADED, [&] { return torrent.totalDownload(); });
    add(KEY_TORRENT_AMOUNT_UPLOADED, [&] { return torrent.totalUpload(); });
    add(KEY_TORRENT_AMOUNT_DOWNLOADED_SESSION, [&] { return torrent.totalPayloadDownload(); });
    add(KEY_TORRENT_AMOUNT_UPLOADED_SESSION, [&] { return torrent.totalPayloadUpload(); });
    add(KEY_TORRENT_AMOUNT_LEFT, [&] { return torrent.remainingSize(); });
    add(KEY_TORRENT_AMOUNT_COMPLETED, [&] { return torrent.completedSize(); });
    add(KEY_TORRENT_CONNECTIONS_COUNT, [&] { return torrent.connectionsCount(); });
    add(KEY_TORRENT_CONNECTIONS_LIMIT, [&] { return torrent.connectionsLimit(); });
    add(KEY_TORRENT_MAX_RATIO, [&] { return effectiveShareLimits.ratioLimit; });
    add(KEY_TORRENT_MAX_SEEDING_TIME, [&] { return effectiveShareLimits.seedingTimeLimit; });
    add(KEY_TORRENT_MAX_INACTIVE_SEEDING_TIME, [&] { return effectiveShareLimits.inactiveSeedingTimeLimit; });
    add(KEY_TORRENT_RATIO, [&] { return adjustRatio(torrent.realRatio()); });
    add(KEY_TORRENT_RATIO_LIMIT, [&] { return shareLimits.ratioLimit; });
    add(KEY_TORRENT_POPULARITY, [&] { return torrent.popularity(); });
    add(KEY_TORRENT_SEEDING_TIME_LIMIT, [&] { return shareLimits.seedingTimeLimit; });
    add(KEY_TORRENT_INACTIVE_SEEDING_TIME_LIMIT, [&] { return shareLimits.inactiveSeedingTimeLimit; });
    add(KEY_TORRENT_SHARE_LIMITS_MODE, [&] { return Utils::String::fromEnum(shareLimits.mode); });
    add(KEY_TORRENT_SHARE_LIMIT_ACTION, [&] { return Utils::String::fromEnum(shareLimits.action); });
    add(KEY_TORRENT_LAST_SEEN_COMPLETE_TIME, [&] { return Utils::DateTime::toSecsSinceEpoch(torrent.lastSeenComplete()); });
    add(KEY_TORRENT_AUTO_TORRENT_MANAGEMENT, [&] { return torrent.isAutoTMMEnabled(); });
    add(KEY_TORRENT_TIME_ACTIVE, [&] { return torrent.activeTime(); });
    add(KEY_TORRENT_SEEDING_TIME, [&] { return torrent.finishedTime(); });
    add(KEY_TORRENT_LAST_ACTIVITY_TIME, [&] { return getLastActivityTime(); });
    add(KEY_TORRENT_AVAILABILITY, [&] { return torrent.distributedCopies(); });
    add(KEY_TORRENT_REANNOUNCE, [&] { return torrent.nextAnnounce(); });
    add(KEY_TORRENT_COMMENT, [&] { return torrent.comment(); });

    return result;
}
