#ifndef JOURNALMODEL_H
#define JOURNALMODEL_H

#include <QAbstractListModel>
#include <QSqlDatabase>
#include <QSet>
#include <QStringList>
#include <QVector>

/*
 * JournalModel — every confirmed detection is logged here.
  * Backed by SQLite (~/.local/share/harbour-fogelit/journal.db),
 * exposed to QML as "Journal" with roles:
 *  id, timestamp, sciName, commonLocal, commonEn,
 *  confidence, lat, lon, imagePath
 */
class JournalModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    // Distinct species among the visible rows (journal header, cover).
    Q_PROPERTY(int speciesCount READ speciesCount NOTIFY countChanged)
    Q_PROPERTY(bool onlyBirds READ onlyBirds WRITE setOnlyBirds NOTIFY onlyBirdsChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        TimestampRole, SciNameRole, CommonLocalRole, CommonEnRole,
        ConfidenceRole, LatRole, LonRole, ImagePathRole, SectionDateRole
    };
    Q_ENUM(Roles)

    explicit JournalModel(QObject *parent = nullptr);
    ~JournalModel() override;

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool onlyBirds() const { return m_onlyBirds; }
    void setOnlyBirds(bool v);
    // Scientific names known to be birds; empty means "unknown, show all".
    void setBirdSpecies(const QStringList &sciNames);

    Q_INVOKABLE int count() const { return m_viewRows.size(); }
    int speciesCount() const;
    // Per-species summary for the detail page:
    // {count, first, last, best} (timestamps as ISO strings).
    Q_INVOKABLE QVariantMap speciesStats(const QString &sciName) const;
    Q_INVOKABLE QVariantMap get(int i) const;
    Q_INVOKABLE void clearAll();
    Q_INVOKABLE void removeAt(int i);
    // whoBIRD-style backup/share: database copy + CSV export into Documents.
    // Returns the written path, or "" on failure.
    Q_INVOKABLE QString exportCsv();
    Q_INVOKABLE QString backupDatabase();

public slots:
    void addDetection(const QString &sciName, const QString &commonLocal,
                      const QString &commonEn, double confidence,
                      const QString &timestamp, double lat, double lon);
    void setImagePath(int id, const QString &path);
    // Wiki hook: imageReady carries a species name, not a row id —
    // fill in rows of that species still missing an image.
    void setImagePathForSpecies(const QString &sciName, const QString &path);

signals:
    void countChanged();
    void onlyBirdsChanged();

private:
    struct Row {
        int id = 0;
        QString timestamp, sciName, commonLocal, commonEn, imagePath;
        double confidence = 0;
        double lat = 0, lon = 0;
    };

    void ensureDb();
    void reload();
    void rebuildViewRows();
    bool isBirdRow(const Row &r) const;
    int viewIndexForRow(int row) const;

    QList<Row> m_rows;
    QVector<int> m_viewRows; // indices into m_rows visible under onlyBirds
    QSet<QString> m_birds;   // empty -> taxonomy unknown, show every row
    bool m_onlyBirds = true;
    QSqlDatabase m_db;
};

#endif
