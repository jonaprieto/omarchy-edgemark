// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "spelling.h"

#include <QDir>
#include <QFile>
#include <QLocale>
#include <QStandardPaths>
#include <hunspell/hunspell.hxx>

Spelling::Spelling(const QString &locale, const QStringList &directories, const QString &wordFile, QObject *parent)
    : QObject(parent), m_wordFile(wordFile.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/edgemark/words.txt" : wordFile) {
    const QString name = locale.isEmpty() ? QLocale::system().name() : locale;
    const QStringList places = directories.isEmpty() ? qEnvironmentVariable("DICPATH").split(':', Qt::SkipEmptyParts) + QStringList{"/usr/share/hunspell", "/usr/share/myspell/dicts"} : directories;
    for (const QString &place : places) {
        const QDir dir(place);
        QStringList found = dir.entryList({name + ".dic"}) + dir.entryList({name.section('_', 0, 0) + "*.dic"}, QDir::Files, QDir::Name);
        found.removeIf([&](const QString &file) { return !dir.exists(QFileInfo(file).completeBaseName() + ".aff"); });
        if (found.isEmpty()) continue;
        const QString base = dir.filePath(QFileInfo(found.first()).completeBaseName());
        m_dictionary = std::make_unique<Hunspell>(QFile::encodeName(base + ".aff").constData(), QFile::encodeName(base + ".dic").constData());
        break;
    }
    QFile file(m_wordFile);
    if (file.open(QIODevice::ReadOnly))
        for (const QString &word : QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts)) m_learned << word;
}

Spelling::~Spelling() = default;

bool Spelling::correct(const QString &word) const {
    if (!m_dictionary || m_learned.contains(word)) return true;
    const auto known = m_known.constFind(word);
    if (known != m_known.cend()) return *known;
    const bool good = m_dictionary->spell(QString(word).replace(QChar(0x2019), '\'').toStdString());
    m_known.insert(word, good);
    return good;
}

QStringList Spelling::suggestions(const QString &word) const {
    QStringList list;
    if (!m_dictionary || word.isEmpty() || correct(word)) return list;
    for (const std::string &one : m_dictionary->suggest(word.toStdString())) list << QString::fromStdString(one);
    return list.mid(0, 5);
}

QString Spelling::autocorrect(const QString &word) const {
    if (word.size() < 3 || word.mid(1) != word.mid(1).toLower() || correct(word)) return {};
    QStringList near;
    for (const QString &one : suggestions(word)) {
        if (one.contains(' ') || one.contains('-')) continue;
        qsizetype from = 0, tail = 0;
        while (from < word.size() && from < one.size() && word[from] == one[from]) ++from;
        while (tail < word.size() - from && tail < one.size() - from && word[word.size() - 1 - tail] == one[one.size() - 1 - tail]) ++tail;
        const QString a = word.mid(from, word.size() - from - tail), b = one.mid(from, one.size() - from - tail);
        if (a.size() == 2 && b.size() == 2 && a[0] == b[1] && a[1] == b[0]) return one;
        if (a.size() <= 1 && b.size() <= 1) near << one;
    }
    return near.size() == 1 ? near.first() : QString();
}

void Spelling::learn(const QString &word) {
    m_learned << word;
    m_known.clear();
    QDir().mkpath(QFileInfo(m_wordFile).path());
    QFile file(m_wordFile);
    if (file.open(QIODevice::Append)) file.write(word.toUtf8() + '\n');
    emit changed();
}
