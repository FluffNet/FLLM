/*
 *  SPDX-FileCopyrightText: 2025 Oliver Beard <olib141@outlook.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#include <QStringList>

#include <KUser>

#include "plasmaloginsettings.h"

#include "usermodel.h"

UserModel::UserModel(QObject *parent)
    : QAbstractListModel(parent)
{
    // TODO: Should use settings for uid limits, and repopulate on change
    populate();
}

int UserModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() || !m_users ? 0 : int(fllm_users_count(m_users.get()));
}

QVariant UserModel::data(const QModelIndex &index, int role) const
{
    if (index.row() < 0 || index.row() >= rowCount()) {
        return {};
    }

    const auto text = [&](uint32_t field) { return qtText(fllm_users_text(m_users.get(),size_t(index.row()),field)); };
    const auto value = [&](uint32_t field) { return fllm_users_value(m_users.get(),size_t(index.row()),field); };

    switch (role) {
    case Qt::DisplayRole:
        return text(4);
    case UserModel::NameRole:
        return text(0);
    case UserModel::RealNameRole:
        return text(1);
    case UserModel::IconRole:
        return text(2);
    case UserModel::HomeDirRole:
        return text(3);
    case UserModel::NeedsPasswordRole:
        return bool(value(2));
    case UserModel::UidRole:
        return int(value(0));
    case UserModel::GidRole:
        return int(value(1));
    }

    return {};
}

QHash<int, QByteArray> UserModel::roleNames() const
{
    QHash<int, QByteArray> roles = QAbstractItemModel::roleNames();
    roles[NameRole] = "name";
    roles[RealNameRole] = "realName";
    roles[IconRole] = "icon";
    roles[HomeDirRole] = "homeDir";
    roles[NeedsPasswordRole] = "needsPassword";
    roles[UidRole] = "uid";
    roles[GidRole] = "gid";
    return roles;
}

int UserModel::indexOfData(const QVariant &data, int role) const
{
    if (data.isNull() || data.toString().isEmpty()) {
        return -1;
    }

    for (int i = 0; i < rowCount(); ++i) {
        if (UserModel::data(index(i, 0), role) == data) {
            return i;
        }
    }

    return -1;
}

void UserModel::populate()
{
    beginResetModel();

    m_users.reset(fllm_users_new(PlasmaLoginSettings::getInstance().minimumUid(),PlasmaLoginSettings::getInstance().maximumUid()));
    for (const KUser &user : KUser::allUsers()) {
        if (!user.isValid()) continue;
        const auto name=user.loginName(), realName=user.property(KUser::UserProperty::FullName).toString();
        const auto icon=user.faceIconPath(), home=user.homeDir(), shell=user.shell();
        const FllmUserRow row{rustText(name),rustText(realName),rustText(icon),rustText(home),rustText(shell),
                              user.userId().nativeId(),user.groupId().nativeId(),user.isValid()};
        fllm_users_offer(m_users.get(),&row);
    }

    endResetModel();
}

#include "moc_usermodel.cpp"
