/*
 *  SPDX-FileCopyrightText: 2025 Oliver Beard <olib141@outlook.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#include <QDir>
#include <QFileSystemWatcher>
#include <QStandardPaths>

#include <KDesktopFile>
#include <KLocalizedString>

#include "sessionmodel.h"

SessionModel::SessionModel(QObject *parent)
    : QAbstractListModel(parent)
{
    // NOTE: /usr/local/share is listed first, then /usr/share, so sessions in the former take precedence
    const QStringList xSessionsDirs =
        QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("xsessions"), QStandardPaths::LocateDirectory);
    const QStringList waylandSessionsDirs =
        QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("wayland-sessions"), QStandardPaths::LocateDirectory);

    // NOTE: SDDM checks for the existence of /dev/dri before including wayland sessions
    // This is not duplicated here — if wayland isn't going to work, then neither is the greeter

    populate(xSessionsDirs, waylandSessionsDirs);

    QFileSystemWatcher *watcher = new QFileSystemWatcher(this);
    watcher->addPaths(xSessionsDirs + waylandSessionsDirs);
    connect(watcher, &QFileSystemWatcher::directoryChanged, [this, xSessionsDirs, waylandSessionsDirs]() {
        populate(xSessionsDirs, waylandSessionsDirs);
    });
}

int SessionModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(fllm_sessions_count(m_sessions.get()));
}

QVariant SessionModel::data(const QModelIndex &index, int role) const
{
    if (index.row() < 0 || index.row() >= int(fllm_sessions_count(m_sessions.get()))) {
        return {};
    }

    const auto name=qtText(fllm_sessions_text(m_sessions.get(),size_t(index.row()),0));
    const auto kind=fllm_sessions_value(m_sessions.get(),size_t(index.row()),0);
    const auto flags=fllm_sessions_value(m_sessions.get(),size_t(index.row()),1);
    const auto ordinal=fllm_sessions_value(m_sessions.get(),size_t(index.row()),2);

    auto getDisplay = [name,kind,flags,ordinal]() {
        const bool shouldAppendType=flags & 1, shouldAppendIndex=flags & 2;
        const auto index=ordinal;
        if (shouldAppendType && shouldAppendIndex) {
            switch (kind) {
            case 0:
                return i18nc("@item:inmenu %1 is the localised name of a desktop session, %2 is the index of the session",
                             "%1 (X11) (%2)",
                             name,
                             index);
            case 1:
                return i18nc("@item:inmenu %1 is the localised name of a desktop session, %2 is the index of the session",
                             "%1 (Wayland) (%2)",
                             name,
                             index);
            }
        } else if (shouldAppendType) {
            switch (kind) {
            case 0:
                return i18nc("@item:inmenu %1 is the localised name of a desktop session", "%1 (X11)", name);
            case 1:
                return i18nc("@item:inmenu %1 is the localised name of a desktop session", "%1 (Wayland)", name);
            }
        } else if (shouldAppendIndex) {
            return i18nc("@item:inmenu %1 is the localised name of a desktop session, %2 is the index of the session", "%1 (%2)", name, index);
        }

        return name;
    };

    switch (role) {
    case Qt::DisplayRole:
        return getDisplay();
    case SessionModel::DisplayNameRole:
        return name;
    case SessionModel::TypeRole:
        return int(kind);
    case SessionModel::FileNameRole:
        return qtText(fllm_sessions_text(m_sessions.get(),size_t(index.row()),2));
    case SessionModel::CommentRole:
        return qtText(fllm_sessions_text(m_sessions.get(),size_t(index.row()),1));
    default:
        break;
    }

    return {};
}

QHash<int, QByteArray> SessionModel::roleNames() const
{
    QHash<int, QByteArray> roles = QAbstractItemModel::roleNames();
    roles[TypeRole] = "type";
    roles[DisplayNameRole] = "displayName";
    roles[CommentRole] = "comment";
    roles[FileNameRole] = "fileName";
    return roles;
}

int SessionModel::indexOfData(const QVariant &data, int role) const
{
    if (data.isNull() || data.toString().isEmpty()) {
        return -1;
    }

    for (int i = 0; i < int(fllm_sessions_count(m_sessions.get())); ++i) {
        if (SessionModel::data(index(i, 0), role) == data) {
            return i;
        }
    }

    return -1;
}

void SessionModel::populate(const QStringList &xSessionsPaths, const QStringList &waylandSessionsPaths)
{
    beginResetModel();

    m_sessions.reset(fllm_sessions_new());
    const auto read = [this](const QStringList &paths,uint32_t kind) {
        for (QDir directory : paths) {
            directory.setNameFilters({QStringLiteral("*.desktop")});
            directory.setFilter(QDir::Files);
            for (const auto &entry : directory.entryList()) {
                const auto path=directory.absoluteFilePath(entry);
                KDesktopFile desktop(path);
                fllm_sessions_offer(m_sessions.get(),kind,rustText(path),rustText(desktop.readName()),rustText(desktop.readComment()));
            }
        }
    };
    read(xSessionsPaths,0);
    read(waylandSessionsPaths,1);
    fllm_sessions_sort(m_sessions.get(),[](FllmText a,FllmText b)->int32_t {
        return QString::localeAwareCompare(qtText(a),qtText(b));
    });
    endResetModel();
}

#include "moc_sessionmodel.cpp"
