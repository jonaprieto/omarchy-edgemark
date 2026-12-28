// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QColor>
#include <QJSEngine>
#include <QQuickTextDocument>
#include <QSyntaxHighlighter>
#include <QVariantList>
#include <memory>

#include "grammar.h"
#include "spelling.h"

class Markdown : public QSyntaxHighlighter {
    Q_OBJECT
    Q_PROPERTY(QQuickTextDocument *target READ target WRITE setTarget NOTIFY styleChanged)
    Q_PROPERTY(QVariantMap style READ style WRITE setStyle NOTIFY styleChanged)
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY styleChanged)
    Q_PROPERTY(bool plain READ plain WRITE setPlain NOTIFY styleChanged)
    Q_PROPERTY(Spelling *spelling READ spelling WRITE setSpelling NOTIFY styleChanged)
    Q_PROPERTY(Grammar *grammar READ grammar WRITE setGrammar NOTIFY styleChanged)
    Q_PROPERTY(int cursor READ cursor WRITE setCursor NOTIFY cursorChanged)
    Q_PROPERTY(QVariantList decorations READ decorations NOTIFY decorationsChanged)

public:
    struct Span {
        int start, length;
        QString kind;
    };

    explicit Markdown(QObject *parent = nullptr) : QSyntaxHighlighter(parent) {}
    ~Markdown() override { attach(nullptr); }

    QQuickTextDocument *target() const { return m_target; }
    void setTarget(QQuickTextDocument *target);
    void attach(QTextDocument *document);
    QVariantMap style() const { return m_style; }
    void setStyle(const QVariantMap &style);
    QString language() const { return m_language; }
    void setLanguage(const QString &language);
    bool plain() const { return m_plain; }
    void setPlain(bool plain);
    Spelling *spelling() const { return m_spelling; }
    void setSpelling(Spelling *spelling);
    Grammar *grammar() const { return m_grammar; }
    void setGrammar(Grammar *grammar);
    int cursor() const { return m_cursor; }
    void setCursor(int position);
    QVariantList decorations() const { return m_decorations; }

    Q_INVOKABLE void setBlockHeight(const QString &key, int height);
    Q_INVOKABLE void setInlineSize(const QString &key, int width, int height);
    Q_INVOKABLE bool isProse(int position) const;
    Q_INVOKABLE QVariantList wordAt(int position) const;
    Q_INVOKABLE QVariantMap issueAt(int position) const;
    Q_INVOKABLE QString load(const QString &text);
    Q_INVOKABLE QString text() const;
    Q_INVOKABLE QVariantMap describe(const QString &name, const QString &content, bool plainFile) const;
    Q_INVOKABLE QString join(const QString &heading, const QString &separator, const QString &body) const;
    Q_INVOKABLE QVariantMap split(const QString &content) const;
    Q_INVOKABLE QString linkAt(int position) const;

    static bool isHeavy(const QString &text);
    static QString languageForFile(const QString &name, const QString &content = {});
    QList<QList<Span>> highlightCode(const QString &code, const QString &language);

signals:
    void styleChanged();
    void cursorChanged();
    void decorationsChanged();

protected:
    void highlightBlock(const QString &text) override;

private:
    struct Fold {
        int height = 0;
        bool first = false;
        bool operator==(const Fold &other) const { return height == other.height && first == other.first; }
    };
    void scan();
    QColor color(const QString &name) const { return m_style.value(name).value<QColor>(); }

    QPointer<QQuickTextDocument> m_target;
    QPointer<Spelling> m_spelling;
    QPointer<Grammar> m_grammar;
    QMetaObject::Connection m_changes, m_words, m_lints;
    QHash<QString, QSize> m_inline;
    QVariantMap m_style;
    QString m_language, m_scanned;
    bool m_plain = false, m_carriageReturns = false;
    int m_cursor = -1, m_cursorBlock = -1;
    QVariantList m_decorations;
    QHash<int, Fold> m_folds;
    QHash<int, QList<Span>> m_code;
    QHash<QString, int> m_heights;
    QHash<QString, QList<QList<Span>>> m_cache;
    std::unique_ptr<QJSEngine> m_engine;
};
