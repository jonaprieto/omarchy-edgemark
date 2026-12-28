// From Omacut (MIT, Copyright (c) 2026 David Heinemeier Hansson).
#pragma once

#include <QObject>
#include <QUrl>
#include <functional>

class FilePicker : public QObject {
    Q_OBJECT

public:
    using Done = std::function<void(const QUrl &)>;
    using QObject::QObject;

    virtual void chooseFolder(const QString &title, const Done &done) = 0;
    virtual void saveFile(const QString &title, const QString &folder, const QString &name, const Done &done) = 0;

signals:
    void failed(const QString &message);
};
