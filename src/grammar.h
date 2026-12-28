#pragma once

#include <QHash>
#include <QObject>
#include <QStringList>
#include <QTimer>

class QProcess;

class Grammar : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)

public:
    struct Issue {
        int start = 0, length = 0;
        QString message;
        QStringList replacements;
    };
    using Lines = QHash<QString, QList<Issue>>;

    explicit Grammar(const QString &program = {}, QObject *parent = nullptr);
    ~Grammar() override;

    bool available() const { return !m_program.isEmpty(); }
    void check(const QString &text);
    void clear();
    QList<Issue> issues(const QString &line) const { return m_lines.value(line); }
    static Lines parse(const QByteArray &json, const QString &text);

signals:
    void changed();

private:
    void start();

    QString m_program, m_text;
    QTimer m_timer;
    QProcess *m_process = nullptr;
    Lines m_lines;
};
