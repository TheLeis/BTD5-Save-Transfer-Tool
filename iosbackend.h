#ifndef IOSBACKEND_H
#define IOSBACKEND_H

#include <QByteArray>
#include <QString>

class QWidget;

class IOSBackend
{
public:
    static bool readSave(QWidget *parent, QByteArray *save, QString *error = nullptr);
    static bool writeSave(QWidget *parent, const QByteArray &save, QString *error = nullptr);
};

#endif // IOSBACKEND_H
