// A simple list model: rows of values under named roles.
#pragma once

#include <QAbstractListModel>

class RowModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    using Row = QVariantList;

    RowModel(const QList<QByteArray> &roles, QObject *parent) : QAbstractListModel(parent), m_roles(roles) { }

    int count() const { return int(m_rows.size()); }
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : count(); }
    QVariant data(const QModelIndex &index, int role) const override
    {
        return m_rows.value(index.row()).value(role - Qt::UserRole);
    }
    QHash<int, QByteArray> roleNames() const override
    {
        QHash<int, QByteArray> names;
        for (int i = 0; i < m_roles.size(); ++i)
            names.insert(Qt::UserRole + i, m_roles.at(i));
        return names;
    }

    // Replaces all rows. With as many rows as before, the view keeps its place.
    void setRows(const QList<Row> &rows)
    {
        if (rows.size() == m_rows.size()) {
            m_rows = rows;
            if (!rows.isEmpty())
                emit dataChanged(index(0), index(count() - 1));
            return;
        }
        beginResetModel();
        m_rows = rows;
        endResetModel();
        emit countChanged();
    }

    void insertRow(int at, const Row &row)
    {
        beginInsertRows({}, at, at);
        m_rows.insert(at, row);
        endInsertRows();
        emit countChanged();
    }

    void removeFirst()
    {
        beginRemoveRows({}, 0, 0);
        m_rows.removeFirst();
        endRemoveRows();
        emit countChanged();
    }

    const QList<Row> &rows() const { return m_rows; }

signals:
    void countChanged();

private:
    QList<QByteArray> m_roles;
    QList<Row> m_rows;
};
