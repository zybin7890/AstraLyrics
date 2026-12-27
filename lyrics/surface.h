#pragma once
#include <array>
#include <QAbstractButton>
#include <QColor>
#include <QFuture>
#include <QImage>
#include <QSettings>
#include <QSlider>

class QDialog;
class QDialogButtonBox;
class QLineEdit;

namespace Lyrics
{
struct Style
{
    QString      family;
    int          size         = 37;
    int          theme        = 0;
    int          alignment    = 0;
    int          floatingSize = 34;
    int          transparency = 85;
    QColor       desktopColor = QColor ( "#8EFFE3" );
    bool         translate = true, phonetic = false, words = true;
    bool         animate = true, duet = true, showHarmony = true;
    bool         theater = false, globalKeys = false;
    bool         light = false;
    static Style read ( QSettings& prefs );
    void         save ( QSettings& prefs ) const;
};

QFont  textFont ( int pixels, QFont::Weight weight = QFont::Normal, const QString& family = {} );
QColor alpha ( QColor color, double opacity );
QColor white ( double opacity = 1 );
QColor mix ( QColor a, QColor b, double fraction );
QImage coverSquare ( const QImage& cover, int pixels );
void   drawCover ( QPainter& p, const QRectF& rect, const QImage& image, qreal radius, bool shadow = true );
void   drawGlyph ( QPainter& p, const QString& name, const QRectF& rect, const QColor& color );
void   applyPalette ();
QIcon  actionIcon ( const QString& name );
QIcon  dialogIcon ( const QString& name, const QColor& ink = QColor ( "#113c30" ) );
void   enableSearchClear ( QLineEdit* field );

QDialogButtonBox* dialogActions ( QDialog& dialog, const QString& ok );

class Atmosphere
{
public:
    void   setSource ( const QImage& image, int theme, bool forLyrics = false );
    void   releaseFrames ();
    void   paint ( QPainter& p, const QRect& area, double seconds, bool theater );
    QColor accent () const
    {
        return colors[ 3 ];
    }
    static qint64 frameAt ( double seconds )
    {
        return qint64 ( seconds * 12. );
    }

private:
    std::array<QColor, 4> colors;
    QImage                mesh, backdrop;
    QFuture<QImage>       pending;
    qint64                previous = -1, scheduled = -1;
    bool                  flat   = false;
    bool                  lyrics = false;
    void                  rebuild ( double seconds, bool theater );
};

class Tool : public QAbstractButton
{
public:
    explicit Tool ( QWidget* parent, QString name, QString label, const QString& tip, int iconSize = 19 );
    QString glyph () const
    {
        return symbol;
    }
    void  setGlyph ( const QString& name );
    void  setHint ( const QString& tip );
    QSize sizeHint () const override;
    int   iconPixels;
    qreal inkOpacity = 1.;
    bool  primary = false, danger = false, compact = false, leftAlign = false, green = false;
    void  setShort ( bool narrow );

protected:
    void paintEvent ( QPaintEvent* ) override;
    void enterEvent ( QEnterEvent* ) override;
    void leaveEvent ( QEvent* ) override;

private:
    QString symbol;
    bool    shortLabel = false;
};

class TrackBar : public QSlider
{
    Q_OBJECT
public:
    explicit TrackBar ( const QString& label, QWidget* parent );
    QSize  sizeHint () const override;
    qint64 duration = 0;
    bool   seek     = false;
signals:
    void committed ( int value );

protected:
    void paintEvent ( QPaintEvent* ) override;
    void mousePressEvent ( QMouseEvent* ) override;
    void mouseReleaseEvent ( QMouseEvent* ) override;
    void mouseMoveEvent ( QMouseEvent* ) override;
    void wheelEvent ( QWheelEvent* ) override;
    void keyPressEvent ( QKeyEvent* ) override;
    void enterEvent ( QEnterEvent* ) override;
    void leaveEvent ( QEvent* ) override;

private:
    int at ( double x ) const;
};
} // namespace Lyrics
