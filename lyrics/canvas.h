#pragma once
#include "playback.h"
#include "surface.h"

#include <memory>
#include <QCache>
#include <QElapsedTimer>
#include <QTimer>
#include <vector>

class QPushButton;

namespace Lyrics
{

struct LineMask;
class Canvas final : public QWidget
{
    Q_OBJECT
public:
    Canvas ( Playback& player, const Style& options, QWidget* parent = nullptr );
    ~Canvas () override;
    void   resetLayout ();
    void   setDocked ( bool enabled );
    void   tick ();
    void   returnToSong ();
    void   showLine ( int index );
    int    indexUnder ( const QPoint& pos ) const;
    QRectF rectFor ( int line ) const;
    bool   browsing () const
    {
        return manual;
    }
    QPoint lastPointer;
signals:
    void browseChanged ( bool browsing );
    void resizeLyrics ( int delta );
    void importRequested ();
    void searchRequested ();
    void sampleRequested ();
    void accountRequested ();
    void menuRequested ( int index, const QPoint& point );
    void activeTextChanged ( const QString& text );

protected:
    void resizeEvent ( QResizeEvent* ) override;
    void paintEvent ( QPaintEvent* ) override;
    void mousePressEvent ( QMouseEvent* ) override;
    void mouseMoveEvent ( QMouseEvent* ) override;
    void mouseReleaseEvent ( QMouseEvent* ) override;
    void leaveEvent ( QEvent* ) override;
    void wheelEvent ( QWheelEvent* ) override;
    void keyPressEvent ( QKeyEvent* ) override;

private:
    struct Row;
    Playback&                         play;
    const Style&                      look;
    std::vector<std::unique_ptr<Row>> rows;
    QCache<int, QImage>               softRows{ 2 * 1024 * 1024 };
    QCache<quint64, LineMask>         wrappedLines;
    QElapsedTimer                     motion;
    QTimer                            timer, resume;
    QPushButton *                     lookup, *local;
    int                               focused = -1, oldFocus = -1, hovered = -1, pressed = -1;
    qreal                             startY = 0, endY = 0, centerY = 0;
    bool                              manual = false, dragging = false, docked = false;
    QPoint                            pressedAt;
    double                            origin = 0;
    void                              moveTo ( int index, bool instant );
    qreal                             targetY ( int index ) const;
    void                              scrollTo ( qreal y, bool instant = false );
    qreal                             offsetAt ( int index ) const;
    double                            motionAt ( int index ) const;
    void                              paintRow ( QPainter&, int index, const QRectF& box, qint64 now );
    void                              enterBrowse ();
    void                              placeActions ();
};
} // namespace Lyrics
