#include "surface.h"

#include "document.h"

#include <cmath>
#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QPushButton>
#include <QStyle>
#include <QStyleFactory>
#include <QtConcurrentRun>
#include <QToolTip>
#include <QWindow>

namespace Lyrics
{
Style Style::read ( QSettings& prefs )
{
    Style s;
    prefs.beginGroup ( "appearance" );
    s.family       = prefs.value ( "family" ).toString ();
    s.size         = qBound ( 20, prefs.value ( "size", s.size ).toInt (), 74 );
    s.theme        = qBound ( 0, prefs.value ( "theme", s.theme ).toInt (), 4 );
    s.alignment    = qBound ( 0, prefs.value ( "alignment", s.alignment ).toInt (), 2 );
    s.floatingSize = qBound ( 16, prefs.value ( "floatingSize", s.floatingSize ).toInt (), 80 );
    s.transparency = qBound ( 0, prefs.value ( "transparency", s.transparency ).toInt (), 100 );
    s.desktopColor = prefs.value ( "desktopColor", s.desktopColor ).value<QColor> ();
    s.translate    = prefs.value ( "translate", s.translate ).toBool ();
    s.phonetic     = prefs.value ( "phonetic", s.phonetic ).toBool ();
    s.words        = prefs.value ( "words", s.words ).toBool ();
    s.animate      = prefs.value ( "animate", s.animate ).toBool ();
    s.duet         = prefs.value ( "duet", s.duet ).toBool ();
    s.showHarmony  = prefs.value ( "harmony", s.showHarmony ).toBool ();
    s.theater      = prefs.value ( "theater", s.theater ).toBool ();
    s.globalKeys   = prefs.value ( "globalKeys", false ).toBool ();
    s.light        = prefs.value ( "light", false ).toBool ();
    prefs.endGroup ();
    return s;
}

void Style::save ( QSettings& prefs ) const
{
    prefs.beginGroup ( "appearance" );
    prefs.setValue ( "family", family );
    prefs.setValue ( "size", size );
    prefs.setValue ( "theme", theme );
    prefs.setValue ( "alignment", alignment );
    prefs.setValue ( "floatingSize", floatingSize );
    prefs.setValue ( "transparency", transparency );
    prefs.setValue ( "desktopColor", desktopColor );
    prefs.setValue ( "translate", translate );
    prefs.setValue ( "phonetic", phonetic );
    prefs.setValue ( "words", words );
    prefs.setValue ( "animate", animate );
    prefs.setValue ( "duet", duet );
    prefs.setValue ( "harmony", showHarmony );
    prefs.setValue ( "theater", theater );
    prefs.setValue ( "globalKeys", globalKeys );
    prefs.setValue ( "light", light );
    prefs.endGroup ();
}

QFont textFont ( int pixels, QFont::Weight weight, const QString& family )
{
    QFont       font = QApplication::font ();
    QStringList families;
    if ( !family.isEmpty () )
        families << family;
#ifdef Q_OS_WIN
    // A single family with CJK coverage avoids a full font fallback scan on the first frame.
    families << "Microsoft YaHei UI";
#else
    families << "Noto Sans" << "Noto Sans CJK SC" << "WenQuanYi Micro Hei" << font.family ();
#endif
    font.setFamilies ( families );
    font.setPixelSize ( pixels );
    font.setWeight ( weight );
    font.setHintingPreference ( QFont::PreferNoHinting );
    return font;
}

QColor alpha ( QColor c, double fraction )
{
    c.setAlphaF ( float ( qBound ( 0.0, fraction, 1.0 ) ) );
    return c;
}
QColor white ( double opacity )
{
    return alpha ( Qt::white, opacity );
}

QColor mix ( QColor a, QColor b, double fraction )
{
    return QColor::fromRgbF (
        float ( a.redF () + fraction * ( b.redF () - a.redF () ) ),
        float ( a.greenF () + fraction * ( b.greenF () - a.greenF () ) ),
        float ( a.blueF () + fraction * ( b.blueF () - a.blueF () ) )
    );
}

QImage coverSquare ( const QImage& cover, int pixels )
{
    if ( cover.isNull () || pixels <= 0 )
        return {};
    const int  side   = qMin ( cover.width (), cover.height () );
    const auto square = cover.width () == cover.height ()
                          ? cover
                          : cover.copy ( ( cover.width () - side ) / 2, ( cover.height () - side ) / 2, side, side );
    return square.scaled ( pixels, pixels, Qt::KeepAspectRatio, Qt::SmoothTransformation );
}

void drawCover ( QPainter& p, const QRectF& r, const QImage& image, qreal radius, bool shadow )
{
    p.save ();
    p.setRenderHints ( QPainter::Antialiasing | QPainter::SmoothPixmapTransform );
    p.setPen ( Qt::NoPen );
    if ( shadow )
    {
        for ( int i = 22; i > 0; --i )
        {
            const double s = i * 0.95;
            p.setBrush ( QColor ( 0, 0, 0, i < 6 ? 8 : 3 ) );
            p.drawRoundedRect ( r.adjusted ( -s, -s * .5 + 8, s, s + 12 ), radius + s, radius + s );
        }
    }
    QPainterPath clip;
    clip.addRoundedRect ( r, radius, radius );
    p.setClipPath ( clip, Qt::IntersectClip );
    p.fillRect ( r, QColor ( "#142335" ) );
    if ( !image.isNull () )
        p.drawImage ( r, image );
    else
    {
        QLinearGradient gradient ( r.topLeft (), r.bottomRight () );
        gradient.setColorAt ( 0, QColor ( "#3d9b99" ) );
        gradient.setColorAt ( 0.56, QColor ( "#245063" ) );
        gradient.setColorAt ( 1, QColor ( "#172635" ) );
        p.fillRect ( r, gradient );
        const auto       c = r.center ();
        const qreal      d = r.width () * .47;
        QConicalGradient disc ( c, 15 );
        for ( int i = 0; i <= 8; ++i )
            disc.setColorAt ( i / 8., i % 2 ? QColor ( "#334554" ) : QColor ( "#09151e" ) );
        p.setBrush ( disc );
        p.drawEllipse ( c, d, d );
        p.setPen ( QPen ( white ( .11 ), .6 ) );
        p.setBrush ( Qt::NoBrush );
        for ( double t = .38; t < 1; t += .023 )
            p.drawEllipse ( c, d * t, d * t );
        p.setPen ( Qt::NoPen );
        p.setBrush ( QColor ( "#bde7d6" ) );
        p.drawEllipse ( c, d * .32, d * .32 );
        drawGlyph ( p, "music", QRectF ( c.x () - d * .14, c.y () - d * .14, d * .28, d * .28 ), QColor ( "#203945" ) );
    }
    p.setClipping ( false );
    p.setPen ( QPen ( white ( .14 ), 1 ) );
    p.setBrush ( Qt::NoBrush );
    p.drawRoundedRect ( r.adjusted ( .5, .5, -.5, -.5 ), radius, radius );
    p.restore ();
}

void drawGlyph ( QPainter& p, const QString& name, const QRectF& rect, const QColor& color )
{
    if ( name.isEmpty () )
        return;
    p.save ();
    p.setRenderHints ( QPainter::Antialiasing | QPainter::SmoothPixmapTransform );
    if ( name == "house" || name == "heart" || name == "books" )
    {
        p.translate ( rect.topLeft () );
        p.scale ( rect.width () / 24., rect.height () / 24. );
        p.setPen ( QPen ( color, 1.95, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin ) );
        p.setBrush ( Qt::NoBrush );
        QPainterPath path;
        if ( name == "house" )
        {
            path.moveTo ( 3, 10 );
            path.lineTo ( 12, 2.5 );
            path.lineTo ( 21, 10 );
            path.lineTo ( 21, 21 );
            path.lineTo ( 15, 21 );
            path.lineTo ( 15, 14 );
            path.lineTo ( 9, 14 );
            path.lineTo ( 9, 21 );
            path.lineTo ( 3, 21 );
            path.closeSubpath ();
        }
        else if ( name == "heart" )
        {
            path.moveTo ( 12, 21 );
            path.cubicTo ( 8.9, 18.2, 2, 13.6, 2, 8.5 );
            path.cubicTo ( 2, 3, 9, 1.4, 12, 6 );
            path.cubicTo ( 15, 1.4, 22, 3, 22, 8.5 );
            path.cubicTo ( 22, 13.6, 15.1, 18.2, 12, 21 );
        }
        else
        {
            path.moveTo ( 4, 3 );
            path.lineTo ( 4, 21 );
            path.moveTo ( 10, 3 );
            path.lineTo ( 10, 21 );
            path.moveTo ( 15, 4 );
            path.lineTo ( 21, 20 );
        }
        p.drawPath ( path );
    }
    else if ( name == "lyrics" )
    {
        p.translate ( rect.topLeft () );
        p.scale ( rect.width () / 24., rect.height () / 24. );
        p.setPen ( QPen ( color, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin ) );
        p.drawLine ( 2, 5, 12, 5 );
        p.drawLine ( 2, 11, 10, 11 );
        p.drawLine ( 2, 17, 6, 17 );
        p.drawLine ( 17, 17, 17, 3 );
        p.drawLine ( 17, 3, 22, 5 );
        p.setPen ( Qt::NoPen );
        p.setBrush ( color );
        p.drawEllipse ( QRectF ( 10, 14, 8, 7 ) );
    }
    else if ( name == "play" || name == "pause" || name == "skip-forward" || name == "skip-back" )
    {
        p.setPen ( Qt::NoPen );
        p.setBrush ( color );
        p.translate ( rect.center () );
        p.scale ( rect.width () / 24., rect.height () / 24. );
        if ( name == "pause" )
        {
            p.drawRoundedRect ( QRectF ( -8, -9, 5.5, 18 ), 1.4, 1.4 );
            p.drawRoundedRect ( QRectF ( 2.5, -9, 5.5, 18 ), 1.4, 1.4 );
        }
        else if ( name == "play" )
        {
            QPainterPath triangle;
            triangle.moveTo ( -6, -8.6 );
            triangle.quadTo ( -6, -10.5, -4.2, -9.5 );
            triangle.lineTo ( 9, -1.6 );
            triangle.quadTo ( 11.6, 0, 9, 1.6 );
            triangle.lineTo ( -4.2, 9.5 );
            triangle.quadTo ( -6, 10.5, -6, 8.6 );
            triangle.closeSubpath ();
            p.drawPath ( triangle );
        }
        else
        {
            if ( name == "skip-back" )
                p.scale ( -1, 1 );
            QPainterPath path;
            path.moveTo ( -8, -7 );
            path.quadTo ( -8, -9.2, -6.2, -8.1 );
            path.lineTo ( 5, -1.2 );
            path.quadTo ( 7, 0, 5, 1.2 );
            path.lineTo ( -6.2, 8.1 );
            path.quadTo ( -8, 9.2, -8, 7 );
            p.drawPath ( path );
            p.drawRoundedRect ( QRectF ( 5.4, -8.3, 3.6, 16.6 ), 1.4, 1.4 );
        }
    }
    else
    {
        QPixmap glyph;
        auto    opaque = color.toRgb ();
        opaque.setAlpha ( 255 );
        const auto key = "AstraLyrics/" + name + "/" + opaque.name ();
        if ( !QPixmapCache::find ( key, &glyph ) )
        {
            glyph = QPixmap ( ":/lyrics/art/icons/" + name + ".png" );
            if ( !glyph.isNull () )
            {
                QPainter tint ( &glyph );
                tint.setCompositionMode ( QPainter::CompositionMode_SourceIn );
                tint.fillRect ( glyph.rect (), opaque );
                tint.end ();
                QPixmapCache::insert ( key, glyph );
            }
        }
        p.setOpacity ( p.opacity () * color.alphaF () );
        p.drawPixmap ( rect, glyph, glyph.rect () );
    }
    p.restore ();
}

static QPixmap actionPixmap ( const QString& name, const QColor& ink )
{
    QPixmap pix ( 48, 48 );
    pix.fill ( Qt::transparent );
    QPainter p ( &pix );
    drawGlyph ( p, name, QRectF ( 3, 3, 42, 42 ), ink );
    p.end ();
    pix.setDevicePixelRatio ( 2 );
    return pix;
}

QIcon actionIcon ( const QString& name )
{
    return QIcon ( actionPixmap ( name, white ( .94 ) ) );
}

QIcon dialogIcon ( const QString& name, const QColor& ink )
{
    QIcon icon ( actionPixmap ( name, ink ) );
    icon.addPixmap ( actionPixmap ( name, QColor ( "#929b98" ) ), QIcon::Disabled );
    return icon;
}

QDialogButtonBox* dialogActions ( QDialog& dialog, const QString& ok )
{
    auto* bar    = new QDialogButtonBox ( QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog );
    auto* accept = bar->button ( QDialogButtonBox::Ok );
    auto* cancel = bar->button ( QDialogButtonBox::Cancel );
    accept->setObjectName ( "dialogAccept" );
    // Keep each action's contrast when keyboard focus changes the default button.
    bar->setStyleSheet (
        "QPushButton{background:#2b3034;color:#f6faf8;outline:0;border:1px solid transparent;"
        "border-radius:12px;padding:0 13px;min-height:34px;font-weight:600;}"
        "QPushButton:hover{background:#3c4547;}QPushButton:pressed{background:#24282b;}"
        "QPushButton#dialogAccept{background:#8ce6c5;color:#113c30;}"
        "QPushButton#dialogAccept:hover{background:#a3f2d6;}QPushButton#dialogAccept:pressed{background:#6acda9;}"
        "QPushButton:focus,QPushButton#dialogAccept:focus{border-color:#edfff6;}"
    );
    accept->setDefault ( true );
    accept->setText ( ok );
    cancel->setText ( QStringLiteral ( "取消" ) );
    accept->setIcon ( dialogIcon ( "check" ) );
    cancel->setIcon ( dialogIcon ( "x", QColor ( "#f6faf8" ) ) );
    for ( auto* action : { accept, cancel } )
    {
        action->setIconSize ( QSize ( 18, 18 ) );
        action->setCursor ( Qt::PointingHandCursor );
    }
    const int width = qMax ( 92, qMax ( accept->sizeHint ().width (), cancel->sizeHint ().width () ) );
    accept->setMinimumWidth ( width );
    cancel->setMinimumWidth ( width );
    QObject::connect ( bar, &QDialogButtonBox::accepted, &dialog, &QDialog::accept );
    QObject::connect ( bar, &QDialogButtonBox::rejected, &dialog, &QDialog::reject );
    return bar;
}

namespace
{
// A stable hit target and ink colour even when the platform's line-edit
// action uses a dark icon or fades in after a programmatic text change.
class SearchClear final : public QAbstractButton
{
    QLineEdit* field;
    void       sync ()
    {
        const bool show = !field->isReadOnly () && !field->text ().isEmpty ();
        if ( show == !isHidden () )
            return;
        auto margins = field->textMargins ();
        margins.setRight ( show ? 26 : 0 );
        field->setTextMargins ( margins );
        setVisible ( show );
    }
    bool eventFilter ( QObject*, QEvent* e ) override
    {
        if ( e->type () == QEvent::Resize || e->type () == QEvent::Show )
            move ( field->width () - width () - 5, ( field->height () - height () ) / 2 );
        if ( e->type () == QEvent::Show || e->type () == QEvent::ReadOnlyChange )
            sync ();
        return false;
    }
    void keyPressEvent ( QKeyEvent* e ) override
    {
        if ( e->key () == Qt::Key_Return || e->key () == Qt::Key_Enter )
        {
            if ( !e->isAutoRepeat () )
                click ();
            return;
        }
        QAbstractButton::keyPressEvent ( e );
    }
    void paintEvent ( QPaintEvent* ) override
    {
        QPainter p ( this );
        p.setRenderHint ( QPainter::Antialiasing );
        p.translate ( width () * .5, height () * .5 );
        if ( underMouse () || isDown () || hasFocus () )
        {
            p.setPen ( hasFocus () ? QPen ( QColor ( "#8ce6c5" ), 1.4 ) : QPen ( Qt::NoPen ) );
            p.setBrush ( white ( isDown () ? .21 : .11 ) );
            p.drawEllipse ( QPointF (), 12., 12. );
        }
        p.setPen ( QPen ( white ( underMouse () || hasFocus () ? 1. : .83 ), 1.7, Qt::SolidLine, Qt::RoundCap ) );
        p.drawLine ( QPointF ( -4.5, -4.5 ), QPointF ( 4.5, 4.5 ) );
        p.drawLine ( QPointF ( -4.5, 4.5 ), QPointF ( 4.5, -4.5 ) );
    }

public:
    explicit SearchClear ( QLineEdit* edit )
        : QAbstractButton ( edit )
        , field ( edit )
    {
        setObjectName ( "clearSearch" );
        setAccessibleName ( QStringLiteral ( "清除搜索内容" ) );
        setToolTip ( accessibleName () );
        setAttribute ( Qt::WA_Hover );
        setFocusPolicy ( Qt::TabFocus );
        setCursor ( Qt::PointingHandCursor );
        setFixedSize ( 28, 28 );
        field->installEventFilter ( this );
        connect ( field, &QLineEdit::textChanged, this, &SearchClear::sync );
        connect (
            this,
            &QAbstractButton::clicked,
            this,
            [ this ]
            {
                // Use an edit, so filters see textEdited and Ctrl+Z can undo it.
                field->setFocus ( Qt::OtherFocusReason );
                field->selectAll ();
                field->del ();
            }
        );
        sync ();
    }
};
} // namespace
void enableSearchClear ( QLineEdit* field )
{
    field->setClearButtonEnabled ( false );
    new SearchClear ( field );
}

void applyPalette ()
{
    if ( QApplication::style ()->name () != QLatin1String ( "fusion" ) )
        QApplication::setStyle ( QStyleFactory::create ( "Fusion" ) );
    QApplication::setFont ( textFont ( 14 ) );
    QPalette p;
    p.setColor ( QPalette::Window, QColor ( "#1d242a" ) );
    p.setColor ( QPalette::WindowText, QColor ( "#f4f7f9" ) );
    p.setColor ( QPalette::Text, QColor ( "#f4f7f9" ) );
    p.setColor ( QPalette::Base, QColor ( "#12181d" ) );
    p.setColor ( QPalette::AlternateBase, QColor ( "#192127" ) );
    p.setColor ( QPalette::Highlight, QColor ( "#86e9c6" ) );
    p.setColor ( QPalette::HighlightedText, QColor ( "#112720" ) );
    p.setColor ( QPalette::Button, QColor ( "#343e47" ) );
    p.setColor ( QPalette::ButtonText, QColor ( "#f1f4f6" ) );
    p.setColor ( QPalette::Link, QColor ( "#8aeecb" ) );
    p.setColor ( QPalette::PlaceholderText, QColor ( "#9eabb5" ) );
    p.setColor ( QPalette::Disabled, QPalette::WindowText, QColor ( "#87939a" ) );
    p.setColor ( QPalette::Disabled, QPalette::Text, QColor ( "#87939a" ) );
    p.setColor ( QPalette::Disabled, QPalette::ButtonText, QColor ( "#87939a" ) );
    p.setColor ( QPalette::ToolTipBase, QColor ( "#141a20" ) );
    p.setColor ( QPalette::ToolTipText, QColor ( "#ffffff" ) );
    QApplication::setPalette ( p );
    qApp->setStyleSheet ( QStringLiteral ( R"(
        QToolTip { color: #f6f7fa; background: #141a20; padding: 5px 8px; border: 1px solid #53616b; }
        QDialog { background: #1b2228; }
        QMenu { color: #f7fbfd; background: #20292f; padding: 6px; border: 1px solid #435059; border-radius: 10px; }
        QMenu::item { padding: 8px 28px 8px 12px; border-radius: 5px; }
        QMenu::item:selected { color: white; background: #3a464d; }
        QMenu::item:disabled { color: #7a8b94; }
        QMenu::separator { height: 1px; background: #3e464b; margin: 5px 6px; }
        QPushButton { color: #f4f7f9; background: #343e47; border: 1px solid #45525c; border-radius: 8px; padding: 8px 12px; }
        QPushButton:hover { background: #43515b; }
        QPushButton:pressed { background: #25343d; }
        QPushButton:default { color: #113c30; background: #8ce6c5; border: 1px solid #97ffda; }
        QPushButton:disabled { color: #7a8690; background: #2c343c; }
        QPushButton:focus, QLineEdit:focus, QPlainTextEdit:focus, QComboBox:focus, QSpinBox:focus { border: 1px solid #8ce6c5; }
        QLineEdit, QPlainTextEdit, QListWidget, QComboBox, QSpinBox { color: #f5f6f9; background: #11191e; border-radius: 8px; border: 1px solid #36434c; padding: 7px 9px; }
        QComboBox { padding-right: 30px; }
        QComboBox::drop-down { width: 28px; subcontrol-origin: border; subcontrol-position: top right; border:0; }
        QComboBox::down-arrow { width: 14px; height: 14px; image:url(:/lyrics/art/icons/chevron-down.png); }
        QComboBox QAbstractItemView { color: #f5f6f9; background: #222d34; border: 1px solid #435059; border-radius: 8px; padding: 5px; outline:0; selection-background-color: #466257; selection-color: white; }
        QComboBox QAbstractItemView::item { min-height: 26px; padding: 3px; border-radius: 5px; }
        QSpinBox { padding-right: 22px; }
        QSpinBox::up-button, QSpinBox::down-button { width:22px; border:0; }
        QSpinBox::up-arrow, QSpinBox::down-arrow { width:12px; height:12px; }
        QSpinBox::up-arrow { image:url(:/lyrics/art/icons/chevron-up.png); }
        QSpinBox::down-arrow { image:url(:/lyrics/art/icons/chevron-down.png); }
        QCheckBox::indicator { width:16px; height:16px; background:#172129; border:1px solid #63717c; border-radius:5px; }
        QCheckBox::indicator:checked { image:url(:/lyrics/art/icons/check.png); background:#1b9065; border-color:#43c292; }
        QCheckBox::indicator:hover { border-color:#8ce6c5; }
        QScrollBar:vertical { width:10px; margin:3px 0; border:none; background:transparent; }
        QScrollBar:horizontal { height:10px; margin:0 3px; border:none; background:transparent; }
        QScrollBar::handle:vertical { margin:0 2px; min-height:26px; border-radius:3px; background:rgba(180,205,211,94); }
        QScrollBar::handle:horizontal { margin:2px 0; min-width:26px; border-radius:3px; background:rgba(180,205,211,94); }
        QScrollBar::handle:hover { background:rgba(195,218,219,155); }
        QScrollBar::add-line, QScrollBar::sub-line, QScrollBar::add-page, QScrollBar::sub-page { width:0; height:0; background:transparent; }
        QSplitter::handle { background:transparent; width:10px; }
        QCheckBox { spacing: 9px; }
        QTabWidget::pane { border: 1px solid #35424c; border-radius: 7px; padding: 10px; }
        QTabBar::tab { color: #c5d0d5; background: transparent; padding: 9px 16px; margin-right: 4px; border-bottom: 2px solid transparent; }
        QTabBar::tab:selected { color: #a6f7da; border-bottom-color: #8ce6c5; }
        QListWidget::item { padding: 8px; border-radius: 5px; }
        QListWidget::item:selected { background: #355449; color: #c3ffe5; }
        QListWidget::item:hover:!selected { background: #2b353d; }
    )" ) );
}

void Atmosphere::setSource ( const QImage& img, int theme, bool forLyrics )
{
    lyrics = forLyrics;
    colors = { QColor ( "#694539" ), QColor ( "#193941" ), QColor ( "#16252f" ), QColor ( "#729994" ) };
    if ( theme == 1 )
        colors = { QColor ( "#236559" ), QColor ( "#194341" ), QColor ( "#0a202d" ), QColor ( "#56bea0" ) };
    else if ( theme == 2 )
        colors = { QColor ( "#693961" ), QColor ( "#442843" ), QColor ( "#23233e" ), QColor ( "#da8597" ) };
    else if ( theme == 3 )
        colors = { QColor ( "#4c557e" ), QColor ( "#192d53" ), QColor ( "#121c38" ), QColor ( "#779fe8" ) };
    else if ( theme == 4 )
        colors = { QColor ( "#2c3036" ), QColor ( "#1b2024" ), QColor ( "#0f1216" ), QColor ( "#73777f" ) };
    else if ( !img.isNull () )
    {
        const QImage map = img.scaled ( 9, 9, Qt::IgnoreAspectRatio, Qt::SmoothTransformation )
                               .convertToFormat ( QImage::Format_RGB32 );
        QColor       light, dark, vivid, lower;
        double       bright = -1, shadow = 2, chroma = -1, lowScore = -1;
        for ( int y = 0; y < 9; ++y )
            for ( int x = 0; x < 9; ++x )
            {
                auto         c     = map.pixelColor ( x, y );
                const double value = c.lightnessF ();
                if ( value > bright )
                {
                    bright = value;
                    light  = c;
                }
                if ( value < shadow )
                {
                    shadow = value;
                    dark   = c;
                }
                const double score = c.hslSaturationF () * ( 1. - std::abs ( .45 - value ) );
                if ( score > chroma )
                {
                    chroma = score;
                    vivid  = c;
                }
                if ( y > 5 && score > lowScore )
                {
                    lowScore = score;
                    lower    = c;
                }
            }
        auto tone = [] ( QColor c, double level )
        {
            return QColor::fromHslF ( c.hslHueF (), qMin ( .65f, c.hslSaturationF () * .78f ), float ( level ) )
                .toRgb ();
        };
        colors =
            { tone ( mix ( vivid, light, .30 ), .34 ), tone ( lower, .20 ), tone ( dark, .105 ), tone ( light, .57 ) };
        if ( lyrics )
        {
            colors[ 1 ] = tone ( lower, .28 );
            colors[ 2 ] = tone ( dark, .13 );
        }
    }
    previous = -1;
    releaseFrames ();
}

void Atmosphere::releaseFrames ()
{
    if ( scheduled < 0 )
        return;
    previous = scheduled = -1;
    backdrop             = {};
    pending              = {};
}

void Atmosphere::rebuild ( double time, bool theater )
{
    mesh            = QImage ( 144, 96, QImage::Format_RGB32 );
    const double ax = .22 + std::sin ( time * .155 ) * .17, ay = .16 + std::cos ( time * .17 ) * .11;
    const double bx = .94 + std::cos ( time * .19 ) * .12, by = .61 + std::sin ( time * .23 ) * .26;
    const double cx = .43 + std::cos ( time * .21 ) * .23, cy = .98 - std::sin ( time * .16 ) * .18;
    const double dx = .86 + std::sin ( time * .22 ) * .23, dy = .04 + std::cos ( time * .18 ) * .16;
    for ( int y = 0; y < mesh.height (); ++y )
    {
        const double v   = double ( y ) / ( mesh.height () - 1 );
        auto*        dst = reinterpret_cast<QRgb*> ( mesh.scanLine ( y ) );
        for ( int x = 0; x < mesh.width (); ++x )
        {
            const double u    = double ( x ) / ( mesh.width () - 1 );
            auto         blob = [ & ] ( double cx, double cy, double r )
            {
                return std::exp ( -r * ( ( u - cx ) * ( u - cx ) * 1.5 + ( v - cy ) * ( v - cy ) ) );
            };
            const double a       = blob ( ax, ay, 3.2 );
            const double b       = blob ( bx, by, lyrics ? 4.8 : 2.6 );
            const double h       = blob ( ax + .08, ay - .10, 8.6 );
            const bool   flowing = lyrics && !theater;
            const double sea     = flowing ? blob ( cx, cy, 7.2 ) : 0.;
            const double sun     = flowing ? blob ( dx, dy, 10.8 ) : 0.;
            const double fade    = ( 1.0 - v * v * .30 ) * ( theater ? .78 : 1. );
            const auto   blend   = [ & ] ( int c0, int c1, int c2, int c3 )
            {
                const double base  = c2 + b * ( c1 - c2 );
                double       color = base + a * ( c0 - base ) + .5 * h * ( c3 - c0 );
                if ( theater )
                    color = .36 * color + .64 * c0 + 35;
                if ( flowing )
                {
                    color += sea * ( 1.34 * c1 - color ) * .83;
                    color += sun * ( c3 - color ) * .52;
                    color += .23 * h * ( c3 - c0 );
                }
                return qBound ( 0, int ( color * fade + .5 ), 255 );
            };
            const int r = blend ( colors[ 0 ].red (), colors[ 1 ].red (), colors[ 2 ].red (), colors[ 3 ].red () );
            const int g =
                blend ( colors[ 0 ].green (), colors[ 1 ].green (), colors[ 2 ].green (), colors[ 3 ].green () );
            const int blue =
                blend ( colors[ 0 ].blue (), colors[ 1 ].blue (), colors[ 2 ].blue (), colors[ 3 ].blue () );
            // Limit bright cover colours behind the white text, retaining their hue.
            // Use a gamma-2 estimate on the small mesh, not the full-size frame.
            const double light = .2126 * r * r + .7152 * g * g + .0722 * blue * blue;
            const double limit = theater ? 82. - 16. * v * v : 89. + 41. * h;
            const double gain  = lyrics && light > limit * limit ? limit / std::sqrt ( light ) : 1.;
            dst[ x ]           = qRgb ( qRound ( r * gain ), qRound ( g * gain ), qRound ( blue * gain ) );
        }
    }
    flat = theater;
}

void Atmosphere::paint ( QPainter& p, const QRect& rect, double seconds, bool theater )
{
    const auto frame = frameAt ( seconds );
    const auto dpr   = p.device ()->devicePixelRatioF ();
    const auto size  = rect.size () * dpr;
    const bool animate =
        lyrics && !theater && seconds > 0 && qint64 ( size.width () ) * size.height () <= 9 * 1024 * 1024;
    if ( frame != previous || theater != flat
         || ( !backdrop.isNull () && ( backdrop.size () != size || backdrop.devicePixelRatio () != dpr ) ) )
    {
        backdrop = {};
        if ( animate && scheduled == frame && pending.isFinished () && !pending.isCanceled () )
        {
            auto ready = pending.takeResult ();
            if ( ready.size () == size )
            {
                ready.setDevicePixelRatio ( dpr );
                backdrop = std::move ( ready );
            }
        }
        if ( backdrop.isNull () )
            rebuild ( seconds, theater );
        previous = frame;
    }
    // The mesh evolves at 12 Hz while words are repainted up to 125 Hz.
    // Prepare just the next frame, without holding a QWidget or waiting for it.
    // A resize, late worker or new track can always use the live mesh above.
    if ( animate && scheduled < frame + 1 && !pending.isRunning () )
    {
        scheduled = frame + 1;
        pending   = QtConcurrent::run (
            [ palette = colors, size, next = scheduled ]
            {
                Atmosphere sky;
                sky.colors = palette;
                sky.lyrics = true;
                sky.rebuild ( next / 12., false );
                return sky.mesh.scaled ( size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation );
            }
        );
    }
    p.setRenderHint ( QPainter::SmoothPixmapTransform );
    if ( backdrop.isNull () )
        p.drawImage ( rect, mesh );
    else
        p.drawImage ( rect.topLeft (), backdrop );
}

Tool::Tool ( QWidget* parent, QString name, QString label, const QString& tip, int size )
    : QAbstractButton ( parent )
    , iconPixels ( size )
    , symbol ( std::move ( name ) )
{
    setText ( label );
    setHint ( tip );
    setFont ( textFont ( 14, QFont::Medium ) );
    setCursor ( Qt::PointingHandCursor );
    setFocusPolicy ( Qt::TabFocus );
    setSizePolicy ( QSizePolicy::Fixed, QSizePolicy::Fixed );
}

void Tool::setGlyph ( const QString& name )
{
    if ( symbol != name )
    {
        symbol = name;
        update ();
    }
}
void Tool::setHint ( const QString& hint )
{
    setToolTip ( hint );
    setAccessibleName ( hint.section ( '\t', 0, 0 ) );
}
void Tool::setShort ( bool narrow )
{
    if ( shortLabel != narrow )
    {
        shortLabel = narrow;
        updateGeometry ();
        update ();
    }
}

QSize Tool::sizeHint () const
{
    const bool textMode = !shortLabel && !text ().isEmpty ();
    const int  side     = primary ? 53 : compact ? 32 : qMax ( 37, iconPixels + 16 );
    return {
        textMode ? fontMetrics ().horizontalAdvance ( text () ) + 24 + ( symbol.isEmpty () ? 0 : iconPixels + 7 )
                 : side,
        side
    };
}
void Tool::enterEvent ( QEnterEvent* e )
{
    QAbstractButton::enterEvent ( e );
    update ();
}
void Tool::leaveEvent ( QEvent* e )
{
    QAbstractButton::leaveEvent ( e );
    update ();
}
void Tool::paintEvent ( QPaintEvent* )
{
    QPainter p ( this );
    p.setRenderHints ( QPainter::Antialiasing | QPainter::TextAntialiasing );
    const bool   hovered  = underMouse () && isEnabled ();
    const bool   textMode = !shortLabel && !text ().isEmpty ();
    const QRectF area     = QRectF ( rect () ).adjusted ( 1, 1, -1, -1 );
    p.setPen ( Qt::NoPen );
    p.setOpacity ( inkOpacity * ( isEnabled () ? 1. : .38 ) );
    QColor ink = white ( hovered || isChecked () ? 1. : .85 );
    if ( green && isChecked () )
        ink = QColor ( "#32e37d" );
    if ( primary )
    {
        p.setBrush ( white ( isDown () ? .78 : hovered ? 1 : .95 ) );
        p.drawEllipse (
            area.adjusted ( isDown () ? 2 : 0, isDown () ? 2 : 0, isDown () ? -2 : 0, isDown () ? -2 : 0 )
        );
        ink = QColor ( "#1a2c32" );
    }
    else if ( hovered || isChecked () || isDown () )
    {
        p.setBrush ( danger && hovered ? QColor ( "#cf3847" ) : white ( isDown () ? .2 : isChecked () ? .115 : .08 ) );
        p.drawRoundedRect ( area, 6, 6 );
    }
    if ( hasFocus () && window ()->testAttribute ( Qt::WA_KeyboardFocusChange ) )
    {
        p.setPen ( QPen ( white ( .8 ), 1.4 ) );
        p.setBrush ( Qt::NoBrush );
        const auto radius = primary ? area.height () / 2. : 6.;
        p.drawRoundedRect ( area, radius, radius );
    }
    const int  iw = symbol.isEmpty () ? 0 : iconPixels + ( textMode ? 7 : 0 );
    const auto caption =
        textMode ? fontMetrics ().elidedText ( text (), Qt::ElideRight, qMax ( 0, width () - iw - 18 ) ) : QString ();
    const int textWidth = textMode ? fontMetrics ().horizontalAdvance ( caption ) : 0;
    const int x         = leftAlign ? 10 : ( width () - textWidth - iw ) / 2;
    drawGlyph ( p, symbol, QRectF ( x, ( height () - iconPixels ) / 2, iconPixels, iconPixels ), ink );
    if ( textMode )
    {
        p.setPen ( ink );
        p.drawText ( QRect ( x + iw, 0, textWidth + 3, height () ), Qt::AlignVCenter | Qt::AlignLeft, caption );
    }
}

TrackBar::TrackBar ( const QString& label, QWidget* parent )
    : QSlider ( Qt::Horizontal, parent )
{
    setAccessibleName ( label );
    setRange ( 0, 100 );
    setMouseTracking ( true );
    setFocusPolicy ( Qt::StrongFocus );
    setCursor ( Qt::PointingHandCursor );
    setSizePolicy ( QSizePolicy::Expanding, QSizePolicy::Fixed );
}
QSize TrackBar::sizeHint () const
{
    return QSize ( 130, 22 );
}
int TrackBar::at ( double x ) const
{
    return qRound ( qBound ( 0.0, ( x - 6. ) / qMax ( 1, width () - 12 ), 1.0 ) * maximum () );
}
void TrackBar::mousePressEvent ( QMouseEvent* e )
{
    if ( e->button () != Qt::LeftButton )
        return;
    setSliderDown ( true );
    setValue ( at ( e->position ().x () ) );
    if ( !seek )
        emit committed ( value () );
}
void TrackBar::mouseMoveEvent ( QMouseEvent* e )
{
    const int v = at ( e->position ().x () );
    if ( isSliderDown () )
    {
        setValue ( v );
        if ( !seek )
            emit committed ( value () );
    }
    if ( seek && duration > 0 )
        QToolTip::showText (
            e->globalPosition ().toPoint () - QPoint ( 20, 33 ),
            clockText ( duration * v / maximum () ),
            this
        );
}
void TrackBar::mouseReleaseEvent ( QMouseEvent* e )
{
    if ( e->button () != Qt::LeftButton || !isSliderDown () )
        return;
    setValue ( at ( e->position ().x () ) );
    setSliderDown ( false );
    emit committed ( value () );
    QToolTip::hideText ();
}
void TrackBar::keyPressEvent ( QKeyEvent* event )
{
    int old = value ();
    QSlider::keyPressEvent ( event );
    if ( value () != old )
        emit committed ( value () );
}
void TrackBar::wheelEvent ( QWheelEvent* event )
{
    setValue ( value () + ( event->angleDelta ().y () > 0 ? 1 : -1 ) * ( seek ? qMax ( 1, maximum () / 50 ) : 4 ) );
    emit committed ( value () );
    event->accept ();
}
void TrackBar::enterEvent ( QEnterEvent* e )
{
    QSlider::enterEvent ( e );
    update ();
}
void TrackBar::leaveEvent ( QEvent* e )
{
    QSlider::leaveEvent ( e );
    update ();
}
void TrackBar::paintEvent ( QPaintEvent* )
{
    QPainter p ( this );
    p.setRenderHint ( QPainter::Antialiasing );
    const bool   active = ( underMouse () || isSliderDown () || hasFocus () ) && isEnabled ();
    const double h = active ? 6 : 4, radius = h / 2;
    const QRectF track ( 6, ( height () - h ) * .5, width () - 12, h );
    p.setPen ( Qt::NoPen );
    p.setBrush ( white ( isEnabled () ? .23 : .12 ) );
    p.drawRoundedRect ( track, radius, radius );
    const auto fraction = double ( value () ) / qMax ( 1, maximum () );
    if ( value () > 0 )
    {
        auto progress = track;
        progress.setWidth ( qMax ( h, track.width () * fraction ) );
        p.setBrush ( white ( active ? 1 : .83 ) );
        p.drawRoundedRect ( progress, radius, radius );
    }
    if ( active )
    {
        p.setBrush ( Qt::white );
        p.drawEllipse ( QPointF ( track.left () + track.width () * fraction, track.center ().y () ), 5.5, 5.5 );
    }
}
} // namespace Lyrics
