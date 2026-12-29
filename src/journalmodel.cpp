#include "journalmodel.h"
#include <QStandardPaths>
#include <QDir>
#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>
#include <QDateTime>
#include <QTextStream>

JournalModel::JournalModel(QObject *parent) : QAbstractListModel(parent)
{
    ensureDb();
    reload();
}

JournalModel::~JournalModel()
{
    // Release the named SQLite connection so repeated app restarts in the
    // same process (selftest/emulator) do not warn about a duplicate name.
    const QString connection = m_db.connectionName();
    m_db = QSqlDatabase();
    QSqlDatabase::removeDatabase(connection);
}

void JournalModel::ensureDb()
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    QString path = dir + QStringLiteral("/journal.db");
    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("journal"));
    m_db.setDatabaseName(path);
    if (!m_db.open()) {
        qWarning() << "journal db open failed" << m_db.lastError();
        return;
    }
    QSqlQuery q(m_db);
    q.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS detections("
        "id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "timestamp TEXT NOT NULL,"
        "sci_name TEXT NOT NULL,"
        "common_local TEXT, common_en TEXT,"
        "confidence REAL NOT NULL,"
        "lat REAL DEFAULT 0, lon REAL DEFAULT 0,"
        "image_path TEXT DEFAULT '')"));
}

bool JournalModel::isBirdRow(const Row &r) const
{
    // Before Labels.csv is available the taxonomy is unknown; showing rows is
    // safer than hiding them based on a missing name map.
    return m_birds.isEmpty() || m_birds.contains(r.sciName);
}

void JournalModel::rebuildViewRows()
{
    m_viewRows.clear();
    for (int i = 0; i < m_rows.size(); ++i) {
        if (!m_onlyBirds || isBirdRow(m_rows.at(i))) m_viewRows << i;
    }
}

int JournalModel::viewIndexForRow(int row) const
{
    return m_viewRows.indexOf(row);
}

void JournalModel::setOnlyBirds(bool v)
{
    if (m_onlyBirds == v) return;
    beginResetModel();
    m_onlyBirds = v;
    rebuildViewRows();
    endResetModel();
    emit onlyBirdsChanged();
    emit countChanged();
}

void JournalModel::setBirdSpecies(const QStringList &sciNames)
{
    QSet<QString> birds;
    for (const QString &sci : sciNames) birds.insert(sci);
    if (birds == m_birds) return;
    beginResetModel();
    m_birds = birds;
    rebuildViewRows();
    endResetModel();
    emit countChanged();
}

void JournalModel::reload()
{
    beginResetModel();
    m_rows.clear();
    QSqlQuery q(m_db);
    q.exec(QStringLiteral("SELECT id,timestamp,sci_name,common_local,common_en,"
                          "confidence,lat,lon,image_path FROM detections "
                          "ORDER BY id DESC"));
    while (q.next()) {
        Row r;
        r.id = q.value(0).toInt();
        r.timestamp = q.value(1).toString();
        r.sciName = q.value(2).toString();
        r.commonLocal = q.value(3).toString();
        r.commonEn = q.value(4).toString();
        r.confidence = q.value(5).toDouble();
        r.lat = q.value(6).toDouble();
        r.lon = q.value(7).toDouble();
        r.imagePath = q.value(8).toString();
        m_rows << r;
    }
    rebuildViewRows();
    endResetModel();
    emit countChanged();
}

int JournalModel::rowCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return m_viewRows.size();
}

QVariant JournalModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_viewRows.size())
        return QVariant();
    const Row &r = m_rows.at(m_viewRows.at(index.row()));
    switch (role) {
    case IdRole: return r.id;
    case TimestampRole: return r.timestamp;
    case SciNameRole: return r.sciName;
    case CommonLocalRole: return r.commonLocal;
    case CommonEnRole: return r.commonEn;
    case ConfidenceRole: return r.confidence;
    case LatRole: return r.lat;
    case LonRole: return r.lon;
    case ImagePathRole: return r.imagePath;
    case SectionDateRole: return r.timestamp.left(10); // ISO yyyy-MM-dd → one section per day
    default: return QVariant();
    }
}

QHash<int, QByteArray> JournalModel::roleNames() const
{
    return {
        {IdRole, "jid"}, {TimestampRole, "timestamp"}, {SciNameRole, "sciName"},
        {CommonLocalRole, "commonLocal"}, {CommonEnRole, "commonEn"},
        {ConfidenceRole, "confidence"}, {LatRole, "lat"}, {LonRole, "lon"},
        {ImagePathRole, "imagePath"}, {SectionDateRole, "sectionDate"}
    };
}

int JournalModel::speciesCount() const
{
    QSet<QString> seen;
    for (int i : m_viewRows) seen.insert(m_rows.at(i).sciName);
    return seen.size();
}

QVariantMap JournalModel::speciesStats(const QString &sciName) const
{
    int count = 0;
    double best = 0;
    QString first, last;
    for (const Row &r : m_rows) {
        if (r.sciName != sciName) continue;
        ++count;
        best = qMax(best, r.confidence);
        // ISO-8601 strings sort chronologically.
        if (first.isEmpty() || r.timestamp < first) first = r.timestamp;
        if (last.isEmpty() || r.timestamp > last) last = r.timestamp;
    }
    QVariantMap m;
    m[QStringLiteral("count")] = count;
    m[QStringLiteral("best")] = best;
    m[QStringLiteral("first")] = first;
    m[QStringLiteral("last")] = last;
    return m;
}

QVariantMap JournalModel::get(int i) const
{
    QVariantMap m;
    if (i < 0 || i >= m_viewRows.size()) return m;
    const Row &r = m_rows.at(m_viewRows.at(i));
    m["jid"] = r.id; m["timestamp"] = r.timestamp; m["sciName"] = r.sciName;
    m["commonLocal"] = r.commonLocal; m["commonEn"] = r.commonEn;
    m["confidence"] = r.confidence; m["lat"] = r.lat; m["lon"] = r.lon;
    m["imagePath"] = r.imagePath;
    return m;
}

void JournalModel::addDetection(const QString &sciName, const QString &commonLocal,
                                const QString &commonEn, double confidence,
                                const QString &timestamp, double lat, double lon)
{
    // De-duplicate: same species within 60 s updates confidence instead of
    // spamming the journal. Update the in-memory row directly — a full
    // reload() on every detection reset the whole model and janked the UI.
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT id FROM detections WHERE sci_name=:s "
                             "AND timestamp > datetime(:t, '-60 seconds') LIMIT 1"));
    q.bindValue(QStringLiteral(":s"), sciName);
    q.bindValue(QStringLiteral(":t"), timestamp);
    if (q.exec() && q.next()) {
        const int id = q.value(0).toInt();
        QSqlQuery u(m_db);
        u.prepare(QStringLiteral("UPDATE detections SET confidence=:c, timestamp=:t WHERE id=:id"));
        u.bindValue(QStringLiteral(":c"), confidence);
        u.bindValue(QStringLiteral(":t"), timestamp);
        u.bindValue(QStringLiteral(":id"), id);
        u.exec();
        for (int i = 0; i < m_rows.size(); ++i) {
            if (m_rows.at(i).id != id) continue;
            m_rows[i].confidence = confidence;
            m_rows[i].timestamp = timestamp;
            const int vi = viewIndexForRow(i);
            if (vi >= 0) emit dataChanged(index(vi), index(vi));
            break;
        }
        return;
    }

    QSqlQuery ins(m_db);
    ins.prepare(QStringLiteral("INSERT INTO detections(timestamp,sci_name,common_local,"
                               "common_en,confidence,lat,lon) "
                               "VALUES(:t,:s,:l,:e,:c,:la,:lo)"));
    ins.bindValue(QStringLiteral(":t"), timestamp);
    ins.bindValue(QStringLiteral(":s"), sciName);
    ins.bindValue(QStringLiteral(":l"), commonLocal);
    ins.bindValue(QStringLiteral(":e"), commonEn);
    ins.bindValue(QStringLiteral(":c"), confidence);
    ins.bindValue(QStringLiteral(":la"), lat);
    ins.bindValue(QStringLiteral(":lo"), lon);
    if (!ins.exec()) {
        qWarning() << "journal insert failed" << ins.lastError();
        return;
    }

    Row row;
    row.id = ins.lastInsertId().toInt();
    row.timestamp = timestamp;
    row.sciName = sciName;
    row.commonLocal = commonLocal;
    row.commonEn = commonEn;
    row.confidence = confidence;
    row.lat = lat;
    row.lon = lon;
    const bool visible = !m_onlyBirds || isBirdRow(row);
    if (visible) beginInsertRows(QModelIndex(), 0, 0);
    m_rows.prepend(row);
    rebuildViewRows();
    if (visible) endInsertRows();
    if (visible) emit countChanged();
}

void JournalModel::setImagePath(int id, const QString &path)
{
    QSqlQuery u(m_db);
    u.prepare(QStringLiteral("UPDATE detections SET image_path=:p WHERE id=:id"));
    u.bindValue(QStringLiteral(":p"), path);
    u.bindValue(QStringLiteral(":id"), id);
    u.exec();
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).id != id) continue;
        m_rows[i].imagePath = path;
        const int vi = viewIndexForRow(i);
        if (vi >= 0) emit dataChanged(index(vi), index(vi));
        break;
    }
}

void JournalModel::setImagePathForSpecies(const QString &sciName, const QString &path)
{
    if (sciName.isEmpty() || path.isEmpty()) return;
    QSqlQuery u(m_db);
    u.prepare(QStringLiteral("UPDATE detections SET image_path=:p "
                             "WHERE sci_name=:s AND (image_path IS NULL OR image_path='')"));
    u.bindValue(QStringLiteral(":p"), path);
    u.bindValue(QStringLiteral(":s"), sciName);
    if (!u.exec()) {
        qWarning() << "journal image update failed" << u.lastError();
        return;
    }
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).sciName != sciName || !m_rows.at(i).imagePath.isEmpty()) continue;
        m_rows[i].imagePath = path;
        const int vi = viewIndexForRow(i);
        if (vi >= 0) emit dataChanged(index(vi), index(vi));
    }
}

static QString csvField(const QString &s)
{
    QString f = s;
    f.replace(QStringLiteral("\""), QStringLiteral("\"\""));
    return QStringLiteral("\"") + f + QStringLiteral("\"");
}

QString JournalModel::exportCsv()
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QDir().mkpath(dir);
    QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QString path = dir + QStringLiteral("/fogelit-journal-") + stamp + QStringLiteral(".csv");
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        qWarning() << "journal export failed" << path;
        return QString();
    }
    QTextStream out(&f);
    out.setCodec("UTF-8");
    out << "timestamp,sci_name,common_local,common_en,confidence,lat,lon,image_path\n";
    for (int row : m_viewRows) {
        const Row &r = m_rows.at(row);
        out << csvField(r.timestamp) << ","
            << csvField(r.sciName) << ","
            << csvField(r.commonLocal) << ","
            << csvField(r.commonEn) << ","
            << QString::number(r.confidence, 'f', 3) << ","
            << QString::number(r.lat, 'f', 6) << ","
            << QString::number(r.lon, 'f', 6) << ","
            << csvField(r.imagePath) << "\n";
    }
    return path;
}

QString JournalModel::backupDatabase()
{
    m_db.commit();
    QString src = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                + QStringLiteral("/journal.db");
    QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QDir().mkpath(dir);
    QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QString dst = dir + QStringLiteral("/fogelit-journal-backup-") + stamp + QStringLiteral(".db");
    if (!QFile::copy(src, dst)) {
        qWarning() << "journal backup failed" << src << "->" << dst;
        return QString();
    }
    return dst;
}

void JournalModel::clearAll()
{
    QSqlQuery q(m_db);
    q.exec(QStringLiteral("DELETE FROM detections"));
    reload();
}

void JournalModel::removeAt(int i)
{
    if (i < 0 || i >= m_viewRows.size()) return;
    int id = m_rows.at(m_viewRows.at(i)).id;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("DELETE FROM detections WHERE id=:id"));
    q.bindValue(QStringLiteral(":id"), id);
    q.exec();
    reload();
}
