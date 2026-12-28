// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "settings.h"

#include <QDir>
#include <QStandardPaths>

namespace {

const QVariantMap &defaults() {
    static const QVariantMap values{
        {"notesFolder", QString()}, {"locations", QStringList()}, {"askLocation", false}, {"hintDismissed", false},
        {"sortBy", "modified"}, {"sortAscending", false},
        {"edge", "both"}, {"panelWidth", 480}, {"animation", "slide"}, {"opaque", false}, {"panelTint", "none"}, {"colorTheme", "omarchy"},
        {"edgeActivation", true}, {"activationDelay", 0.15}, {"excludeCorners", true}, {"seamEdges", false},
        {"dismissal", "auto"}, {"toggleDelay", 0.3}, {"autoHide", true}, {"hideDelay", 0.2}, {"hideOnClickOutside", true},
        {"singleClick", true}, {"hoverPeek", true}, {"hoverDelay", 0.35}, {"spacePreview", true},
        {"swipeBack", true}, {"swipeNotes", true}, {"swipeSensitivity", 0.5},
        {"fontFamily", QString()}, {"monoFamily", QString()}, {"fontSize", 16}, {"checkbox", "square"}, {"spellCheck", true}, {"grammarCheck", false}, {"autocorrect", false},
        {"tagLabels", QVariantMap()},
        {"keyNewNote", "Ctrl+N"}, {"keyNewFolder", "Ctrl+Shift+N"}, {"keySearch", "Ctrl+F"}, {"keySearchAll", "Ctrl+Shift+F"}, {"keyPin", "Ctrl+P"},
        {"keyPreviousNote", "Alt+Left"}, {"keyNextNote", "Alt+Right"}, {"keyCopyPaths", "Ctrl+Shift+C"},
        {"syncEnabled", false}, {"syncAccount", QString()}, {"syncDebounce", 120}, {"syncTemplate", "notes: {date}"},
        {"syncOnQuit", true}, {"syncGists", true}, {"gistAutoPush", true}, {"gistDebounce", 10}, {"hiddenGists", QStringList()},
        {"guardEnabled", true}, {"allowedHashes", QStringList()},
        {"recipient", QString()}, {"keyStore", "keyring"}, {"passVault", "Personal"}, {"passItem", "EdgeMark encryption key"}, {"idleMinutes", 10}, {"lockOnLeave", true}, {"historyWarningShown", false},
        {"reminders", QVariantMap()},
    };
    return values;
}

const QHash<QString, std::pair<double, double>> &limits() {
    static const QHash<QString, std::pair<double, double>> values{
        {"panelWidth", {320, 2400}}, {"activationDelay", {0, 2}}, {"toggleDelay", {0.05, 2}}, {"hideDelay", {0, 5}},
        {"hoverDelay", {0.1, 3}}, {"swipeSensitivity", {0, 1}}, {"fontSize", {11, 28}}, {"syncDebounce", {30, 600}},
        {"gistDebounce", {5, 600}}, {"idleMinutes", {1, 240}},
    };
    return values;
}

} // namespace

Settings::Settings(const QString &file, QObject *parent)
    : QQmlPropertyMap(this, parent),
      m_file(file.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/edgemark/settings.ini" : file,
             QSettings::IniFormat) {
    for (auto it = defaults().cbegin(); it != defaults().cend(); ++it)
        insert(it.key(), sane(it.key(), m_file.value(it.key(), it.value()), it.value()));
    if (value("notesFolder").toString().isEmpty()) insert("notesFolder", QDir::homePath() + "/EdgeMark");
}

QVariant Settings::sane(const QString &key, const QVariant &value, const QVariant &fallback) {
    QVariant result = value;
    if (!result.convert(fallback.metaType())) return fallback;
    if (const auto limit = limits().constFind(key); limit != limits().cend()) {
        const double number = result.toDouble();
        if (number != number) return fallback;
        result = std::clamp(number, limit->first, limit->second);
        result.convert(fallback.metaType());
    }
    return result;
}

QVariant Settings::defaultValue(const QString &key) const {
    return defaults().value(key);
}

void Settings::store(const QString &key, const QVariant &value) {
    m_file.setValue(key, value);
    m_file.sync();
    emit edited(key);
}

QVariant Settings::updateValue(const QString &key, const QVariant &input) {
    const QVariant result = sane(key, input, defaults().value(key));
    QMetaObject::invokeMethod(this, [this, key, result] { store(key, result); }, Qt::QueuedConnection);
    return result;
}

void Settings::set(const QString &key, const QVariant &input) {
    const QVariant result = sane(key, input, defaults().value(key));
    if (value(key) == result) return;
    insert(key, result);
    emit valueChanged(key, result);
    store(key, result);
}

SyncOptions Settings::syncOptions() const {
    SyncOptions options;
    options.enabled = value("syncEnabled").toBool();
    options.account = value("syncAccount").toString();
    options.debounceSeconds = value("syncDebounce").toInt();
    options.commitTemplate = value("syncTemplate").toString();
    options.pushOnQuit = value("syncOnQuit").toBool();
    options.syncGists = value("syncGists").toBool();
    options.gistAutoPush = value("gistAutoPush").toBool();
    options.gistDebounceSeconds = value("gistDebounce").toInt();
    options.guard = value("guardEnabled").toBool();
    const QStringList allowed = value("allowedHashes").toStringList(), hidden = value("hiddenGists").toStringList();
    options.allowedHashes = QSet<QString>(allowed.begin(), allowed.end());
    options.hiddenGists = QSet<QString>(hidden.begin(), hidden.end());
    return options;
}

void Settings::storeSyncOptions(const SyncOptions &options) {
    QStringList allowed = options.allowedHashes.values(), hidden = options.hiddenGists.values();
    allowed.sort();
    hidden.sort();
    set("allowedHashes", allowed);
    set("hiddenGists", hidden);
}
