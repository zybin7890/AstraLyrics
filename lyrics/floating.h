#pragma once
#include "playback.h"
#include "surface.h"

#include <QPropertyAnimation>
#include <QTextLayout>
#include <QWidget>

namespace Lyrics
{
class Floating final : public QWidget
{
    Q_OBJECT
    Q_PROPERTY ( qreal expansion READ expansion WRITE setExpansion )
public:
    enum class Kind
    {
        Desktop,
        Island,
        Dock
    };
    Floating ( Kind kind, Playback& playback, QSettings& preferences, Style& style, QWidget* owner );
    Kind kind () const
    {
        return type;
    }
    bool isLocked () const
    {
        return locked;
    }
    void    lock ( bool flag );
    void    toggle ();
    void    relocate ( bool reset = false );
    void    refresh ();
    void    advance ();
    QString key () const;
    qreal   expansion () const
    {
        return progress;
    }
    void setExpansion ( qreal amount );
signals:
    void restoreRequested ();
    void configureRequested ();
    void closed ();
    void lockChanged ( bool locked );
    void styleChanged ();
    void message ( const QString& text );

protected:
    void paintEvent ( QPaintEvent* ) override;
    void mousePressEvent ( QMouseEvent* ) override;
    void mouseDoubleClickEvent ( QMouseEvent* ) override;
    void mouseMoveEvent ( QMouseEvent* ) override;
    void mouseReleaseEvent ( QMouseEvent* ) override;
    void enterEvent ( QEnterEvent* ) override;
    void leaveEvent ( QEvent* ) override;
    void wheelEvent ( QWheelEvent* ) override;
    void contextMenuEvent ( QContextMenuEvent* ) override;
    void closeEvent ( QCloseEvent* ) override;

private:
    Kind               type;
    Playback&          play;
    QSettings&         prefs;
    Style&             look;
    bool               locked = false, hovered = false, moved = false;
    QPoint             dragOffset, down;
    QPropertyAnimation opening;
    qreal              progress     = 0;
    int                compactWidth = 0, current = -1;
    bool               movingCaption = false;
    struct Caption
    {
        QTextLayout layout;
        QString     source;
        QFont       font;
        int         width  = 0;
        bool        scroll = false;
        void        prepare ( const QString& text, QFont face, int space, bool allowScroll, bool fit );
    } primary, secondary;
    QImage       thumb;
    QList<Tool*> actions;
    Tool *       togglePlay, *previous, *next;
    QString      activeText () const;
    QString      secondaryText () const;
    void         animate ( bool expand );
    void         paintCaption ( QPainter& p, const QRectF& rect, int pointSize, bool subtitle = false );
    void         savePosition ();
};
} // namespace Lyrics
