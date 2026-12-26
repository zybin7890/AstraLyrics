#pragma once
#include <array>
#include <QSettings>
#include <QWidget>

class QComboBox;
namespace Lyrics
{
class Sources final : public QWidget
{
    Q_OBJECT
public:
    explicit Sources ( QWidget* parent = nullptr );
    void               setOrder ( const QStringList& providers );
    QStringList        order () const;
    QString            description () const;
    static QStringList read ( QSettings& prefs, bool automatic );
    void               save ( QSettings& prefs, bool automatic ) const;
signals:
    void changed ();

private:
    std::array<QComboBox*, 3> priorities;
    void                      select ( int rank, const QString& previous );
};
} // namespace Lyrics
