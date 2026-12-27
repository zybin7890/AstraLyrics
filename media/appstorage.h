#pragma once

#include <QStandardPaths>
#ifdef Q_OS_WIN
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#endif

class AppStorage
{
#ifdef Q_OS_WIN
    static inline QString data;
#endif

public:
    // Choose once, before creating the main window or either media client.
    static QString configure ( const QString& applicationDir )
    {
#ifdef Q_OS_WIN
        const QDir folder ( applicationDir );
        if ( QFileInfo ( folder, "portable.flag" ).isFile () )
        {
            data = folder.filePath ( "Data" );
            // Keep default QSettings and its system-wide fallback inside the copy,
            // even when the portable folder is read-only.
            QSettings::setPath ( QSettings::IniFormat, QSettings::UserScope, data );
            QSettings::setPath ( QSettings::IniFormat, QSettings::SystemScope, data + "/Defaults" );
            QSettings::setDefaultFormat ( QSettings::IniFormat );
            return data;
        }
#else
        Q_UNUSED ( applicationDir )
#endif
        return QStandardPaths::writableLocation ( QStandardPaths::AppConfigLocation );
    }

    static bool portable ()
    {
#ifdef Q_OS_WIN
        return !data.isEmpty ();
#else
        return false;
#endif
    }

    static QString cacheDirectory ()
    {
#ifdef Q_OS_WIN
        if ( portable () )
            return data + "/Cache";
#endif
        return QStandardPaths::writableLocation ( QStandardPaths::CacheLocation );
    }
};
