/*
 *  SPDX-FileCopyrightText: 2025 Oliver Beard <olib141@outlook.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#pragma once

#include <QAbstractListModel>
#include <QUrl>

#include "core.h"
#include <memory>

class UserModel : public QAbstractListModel
{
    Q_OBJECT

    Q_PROPERTY(int count READ rowCount CONSTANT)

public:
    UserModel(QObject *parent = nullptr);
    ~UserModel() override = default;

    enum UserRoles {
        NameRole = Qt::UserRole + 1,
        RealNameRole,
        IconRole,
        HomeDirRole,
        NeedsPasswordRole,
        UidRole,
        GidRole
    };
    Q_ENUM(UserRoles)

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE int indexOfData(const QVariant &data, int role = Qt::DisplayRole) const;

private:
    void populate();

    std::unique_ptr<FllmUsers, decltype(&fllm_users_free)> m_users{nullptr,fllm_users_free};
};
