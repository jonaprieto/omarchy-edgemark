// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "rows.h"

QVariant Rows::data(const QModelIndex &index, int role) const {
    return role == Qt::UserRole ? QVariant(m_rows.value(index.row())) : QVariant();
}

QStringList Rows::keys() const {
    QStringList keys;
    for (const QVariantMap &row : m_rows) keys << row.value("key").toString();
    return keys;
}

void Rows::setRows(const QList<QVariantMap> &rows) {
    const auto same = [](const QVariantMap &a, const QVariantMap &b) { return a.value("key") == b.value("key"); };
    const qsizetype before = m_rows.size(), shorter = std::min(before, rows.size());
    qsizetype head = 0, tail = 0;
    while (head < shorter && same(m_rows[head], rows[head])) ++head;
    while (tail < shorter - head && same(m_rows[before - 1 - tail], rows[rows.size() - 1 - tail])) ++tail;
    if (before - tail > head) {
        beginRemoveRows({}, int(head), int(before - tail - 1));
        m_rows.remove(head, before - tail - head);
        endRemoveRows();
    }
    if (rows.size() - tail > head) {
        beginInsertRows({}, int(head), int(rows.size() - tail - 1));
        for (qsizetype i = head; i < rows.size() - tail; ++i) m_rows.insert(i, rows[i]);
        endInsertRows();
    }
    for (qsizetype i = 0; i < rows.size(); ++i) {
        if (m_rows[i] == rows[i]) continue;
        m_rows[i] = rows[i];
        emit dataChanged(index(int(i)), index(int(i)));
    }
    if (before != rows.size()) emit countChanged();
}
