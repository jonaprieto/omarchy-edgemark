// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QAbstractListModel>
#include <QVariantMap>

class Rows : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    using QAbstractListModel::QAbstractListModel;

    int count() const { return int(m_rows.size()); }
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : count(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override { return {{Qt::UserRole, "row"}}; }

    const QList<QVariantMap> &rows() const { return m_rows; }
    QStringList keys() const;
    void setRows(const QList<QVariantMap> &rows);
    Q_INVOKABLE QVariantMap get(int index) const { return m_rows.value(index); }
    Q_INVOKABLE int indexOf(const QString &key) const { return int(keys().indexOf(key)); }

signals:
    void countChanged();

private:
    QList<QVariantMap> m_rows;
};
