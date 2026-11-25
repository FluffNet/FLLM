// Modified by FluffNet LLC, 2026-10-29.
/*
    SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>

    SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "candidatemodel.h"
#include <QPointer>

CandidateModel::CandidateModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int CandidateModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(fllm_candidates_len(m_state.get()));
}

QVariant CandidateModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || size_t(index.row()) >= fllm_candidates_len(m_state.get())) {
        return {};
    }

    const auto text = qtText(fllm_candidates_at(m_state.get(), size_t(index.row())));

    switch (role) {
    case DisplayRole:
    case Qt::DisplayRole:
        return text;
    case InsertTextRole:
        return text;
    case DescriptionRole:
        return QString();
    case CategoryRole:
        return QString();
    case KeywordsRole:
        return QStringList();
    default:
        return {};
    }
}

QHash<int, QByteArray> CandidateModel::roleNames() const
{
    return {
        {DisplayRole, "display"},
        {InsertTextRole, "insertText"},
        {DescriptionRole, "description"},
        {CategoryRole, "category"},
        {KeywordsRole, "keywords"},
    };
}

QString CandidateModel::query() const
{
    return qtText(fllm_candidates_property(m_state.get(), true));
}

void CandidateModel::setQuery(const QString &query)
{
    if (!fllm_candidates_set_property(m_state.get(), true, rustText(query))) {
        return;
    }
    Q_EMIT queryChanged();
}

QString CandidateModel::triggerId() const
{
    return qtText(fllm_candidates_property(m_state.get(), false));
}

void CandidateModel::setTriggerId(const QString &triggerId)
{
    if (!fllm_candidates_set_property(m_state.get(), false, rustText(triggerId))) {
        return;
    }
    Q_EMIT triggerIdChanged();
}

void CandidateModel::setCandidates(const QStringList &candidates)
{
    const QPointer<CandidateModel> guard(this);
    beginResetModel();
    if (!guard) return;
    QList<FllmText> rows;
    rows.reserve(candidates.size());
    for (const auto &text : candidates) rows.append(rustText(text));
    fllm_candidates_replace(m_state.get(), rows.constData(), size_t(rows.size()));
    endResetModel();
}

void CandidateModel::clear()
{
    const QPointer<CandidateModel> guard(this);
    beginResetModel();
    if (!guard) return;
    fllm_candidates_replace(m_state.get(), nullptr, 0);
    endResetModel();
}

QString CandidateModel::insertTextAt(int index) const
{
    if (index < 0 || size_t(index) >= fllm_candidates_len(m_state.get())) {
        return {};
    }
    return qtText(fllm_candidates_at(m_state.get(), size_t(index)));
}

#include "moc_candidatemodel.cpp"
