// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <memory>

class Hunspell;

class Spelling : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)

public:
    explicit Spelling(const QString &locale = {}, const QStringList &directories = {}, const QString &wordFile = {}, QObject *parent = nullptr);
    ~Spelling() override;

    bool available() const { return bool(m_dictionary); }
    bool correct(const QString &word) const;
    Q_INVOKABLE QStringList suggestions(const QString &word) const;
    Q_INVOKABLE QString autocorrect(const QString &word) const;
    Q_INVOKABLE void learn(const QString &word);

signals:
    void changed();

private:
    std::unique_ptr<Hunspell> m_dictionary;
    QString m_wordFile;
    QSet<QString> m_learned;
    mutable QHash<QString, bool> m_known;
};
