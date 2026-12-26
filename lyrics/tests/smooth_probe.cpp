// Opt-in Windows raster benchmark. Uses the real application, preview clock,
// update requests and backing store. No media session, tray, login or audio.
// clang-format off
#include "window.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFontInfo>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QScreen>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>
#include <windows.h>
#include <algorithm>
#include <vector>
// clang-format on

using namespace Lyrics;
namespace
{
double cpuMs ()
{
    FILETIME created, exited, kernel, user;
    if ( !GetProcessTimes ( GetCurrentProcess (), &created, &exited, &kernel, &user ) )
        qFatal ( "GetProcessTimes failed" );
    auto ticks = [] ( FILETIME t )
    {
        return ( quint64 ( t.dwHighDateTime ) << 32 ) | t.dwLowDateTime;
    };
    return double ( ticks ( kernel ) + ticks ( user ) ) / 10000.;
}

struct Frame
{
    double begin = 0, end = 0, root = 0, canvas = 0;
    qint64 position = 0;
    int    row      = 0;
    double dirty    = 0;
};
struct Probe final : QApplication
{
    using QApplication::QApplication;
    Window*            window = nullptr;
    Canvas*            canvas = nullptr;
    QElapsedTimer      clock;
    std::vector<Frame> frames;
    Frame*             current = nullptr;
    double             ms () const
    {
        return clock.nsecsElapsed () / 1.e6;
    }
    bool notify ( QObject* target, QEvent* event ) override
    {
        if ( window && target == window && event->type () == QEvent::UpdateRequest && !current )
        {
            Frame f;
            current            = &f;
            f.begin            = ms ();
            const bool handled = QApplication::notify ( target, event );
            f.end              = ms ();
            current            = nullptr;
            if ( f.root > 0 || f.canvas > 0 )
            {
                f.position = window->transport ().position ();
                f.row      = window->transport ().currentLine ();
                frames.push_back ( f );
            }
            return handled;
        }
        if ( current && event->type () == QEvent::Paint && ( target == window || target == canvas ) )
        {
            if ( target == window )
            {
                auto& region = static_cast<QPaintEvent*> ( event )->region ();
                for ( const auto& r : region )
                    current->dirty += r.width () * r.height ();
                current->dirty /= window->width () * window->height ();
            }
            const auto begin   = ms ();
            const bool handled = QApplication::notify ( target, event );
            ( target == window ? current->root : current->canvas ) += ms () - begin;
            return handled;
        }
        return QApplication::notify ( target, event );
    }
};

void waitFor ( int ms )
{
    QEventLoop loop;
    QTimer::singleShot ( ms, Qt::PreciseTimer, &loop, &QEventLoop::quit );
    loop.exec ();
}

QImage artwork ()
{
    QImage   img ( 1000, 1000, QImage::Format_RGB32 );
    QPainter p ( &img );
    p.setRenderHint ( QPainter::Antialiasing );
    QLinearGradient sky ( 280, 0, 550, 1000 );
    sky.setColorAt ( 0, QColor ( "#384859" ) );
    sky.setColorAt ( .48, QColor ( "#de9086" ) );
    sky.setColorAt ( .66, QColor ( "#ffc798" ) );
    sky.setColorAt ( 1, QColor ( "#4c6d8a" ) );
    p.fillRect ( img.rect (), sky );
    p.setPen ( Qt::NoPen );
    p.setBrush ( QColor ( "#ffdda8" ) );
    p.drawEllipse ( QPoint ( 630, 472 ), 136, 136 );
    for ( int i = 0; i < 7; ++i )
    {
        QPainterPath ridge;
        const double y = 512 + i * 72;
        ridge.moveTo ( -10, 1000 );
        ridge.lineTo ( -10, y - 88 );
        ridge.cubicTo ( 122, y + ( i % 2 ? -110 : 165 ), 435, y + ( i % 2 ? 100 : -92 ), 655, y + 44 );
        ridge.cubicTo ( 770, y + 124, 890, y - 140, 1008, y - 44 );
        ridge.lineTo ( 1010, 1010 );
        ridge.closeSubpath ();
        p.fillPath ( ridge, mix ( QColor ( "#9c7685" ), QColor ( "#162640" ), i / 6. ) );
    }
    p.end ();
    return img;
}

Document verse ( const QString& scene )
{
    const QStringList lines{
        "你看见远处的信号了吗",
        "落日还在山背后停留",
        "石阶上斑驳的松针",
        "连成一条微亮的线",
        "纸船经过无人的桥",
        "我向晚风借了一盏灯",
        "微光落在你的肩上",
        "拍下天边的云和海",
        "山野安静得像一座岛",
        "林中的回声慢慢散去",
        "蓝色的影子跟着我们",
        "在黄昏的另一端相逢"
    };
    const QStringList sub{
        "A signal in the distance",
        "Sunset lingers on the other side",
        "Pine needles on the steps",
        "A thin line of light",
        "A paper boat beneath the bridge",
        "A lantern from the evening breeze",
        "A glimmer on your shoulder",
        "A frame of sky and sea",
        "The stillness of an island",
        "Echoes fade into the trees",
        "Shadows in blue follow us",
        "Meet me at the edge of dusk"
    };
    Document d;
    d.timed             = true;
    const bool rapid    = scene == "transition" || scene == "large";
    const int  duration = rapid ? 825 : 12000;
    for ( int i = 0; i < 24; ++i )
    {
        Line line;
        line.start       = i * duration;
        line.end         = line.start + duration;
        line.text        = lines[ i % lines.size () ];
        line.translation = sub[ i % sub.size () ];
        if ( ( scene == "wrap" || scene == "tall" ) && i == 5 )
        {
            line.text = lines.join ( QStringLiteral ( "，" ) ).repeated ( scene == "tall" ? 2 : 1 );
            line.translation.clear ();
        }
        if ( scene != "ambient" )
        {
            const int n = int ( line.text.size () );
            for ( int k = 0; k < n; ++k )
                line.words.append ( { k, 1, line.start + k * duration / n, line.start + ( k + 1 ) * duration / n } );
        }
        d.lines.append ( line );
    }
    d.length = d.lines.last ().end;
    return d;
}

void scene ( Probe& app, const QDir& out, const QString& name, int duration, QTextStream& summary )
{
    QTemporaryDir tmp ( out.filePath ( "prefs-XXXXXX" ) );
    if ( !tmp.isValid () )
        qFatal ( "Cannot create temporary settings" );
    Window w ( tmp.filePath ( "probe.ini" ) );
    w.setAttribute ( Qt::WA_ShowWithoutActivating );
    if ( QGuiApplication::platformName () == "windows" )
        w.setAttribute ( Qt::WA_DontShowOnScreen );
    auto&      p   = w.transport ();
    auto       doc = verse ( name );
    const auto ms  = doc.lines[ 5 ].start
                   + ( name == "wrap" || name == "tall"          ? 3200
                       : name == "transition" || name == "large" ? 190
                                                                 : 1800 );
    p.useMatch ( doc, "风里的灯", "暮色观测站", doc.length, "" );
    p.applyCover ( artwork () );
    p.seek ( ms );
    w.showSong ( true );
    w.resize ( name == "large" ? QSize ( 1706, 960 ) : QSize ( 1280, 800 ) );
    w.show ();
    auto* canvas = w.findChild<Canvas*> ( "lyricsCanvas" );
    waitFor ( 760 );
    if ( !canvas || !canvas->isVisible () || p.connection ().isEnabled () || p.mode () != Playback::Mode::Preview
         || p.currentLine () != 5 || p.playing () )
        qFatal ( "Preview not isolated or incorrect initial row" );
    auto capture = [ & ] ( const QString& tag )
    {
        auto image = w.grab ().toImage ();
        if ( !image.save ( out.filePath ( name + tag + ".png" ) ) )
            qFatal ( "Screenshot failed" );
    };
    capture ( "-fixed" );
    const auto initialTop = canvas->rectFor ( 5 ).top ();
    if ( name != "paused" )
    {
        p.toggle ();
        waitFor ( 810 );
        if ( !p.playing () )
            qFatal ( "Preview clock did not start" );
    }
    app.frames.clear ();
    app.frames.reserve ( 1200 );
    app.canvas       = canvas;
    app.window       = &w;
    const double cpu = cpuMs ();
    app.clock.start ();
    waitFor ( duration );
    const auto   wall = app.ms ();
    const double used = cpuMs () - cpu;
    app.window        = nullptr;
    app.canvas        = nullptr;
    if ( name != "paused" )
    {
        if ( app.frames.empty () || p.connection ().isEnabled () )
            qFatal ( "No paint events or unexpected follow session" );
        if ( name == "tall" && qAbs ( canvas->rectFor ( 5 ).top () - initialTop ) < 100. )
            qFatal ( "The tall line did not advance through the viewport" );
        if ( ( name == "transition" || name == "large" ) && p.currentLine () < 10 )
            qFatal ( "Preview did not advance through all expected transitions" );
        capture ( "-live" );
        p.toggle ();
    }
    QFile file ( out.filePath ( name + ".csv" ) );
    if ( !file.open ( QIODevice::WriteOnly ) )
        qFatal ( "Cannot open frame trace" );
    QTextStream csv ( &file );
    csv.setRealNumberNotation ( QTextStream::FixedNotation );
    csv.setRealNumberPrecision ( 5 );
    csv << "begin_ms,end_ms,root_ms,canvas_ms,dirty_fraction,preview_ms,line\n";
    for ( const auto& f : app.frames )
        csv << f.begin << ',' << f.end << ',' << f.root << ',' << f.canvas << ',' << f.dirty << ',' << f.position << ','
            << f.row << '\n';
    summary << name << ',' << w.width () << ',' << w.height () << ',' << w.devicePixelRatioF () << ','
            << w.screen ()->refreshRate () << ',' << wall << ',' << used << ',' << app.frames.size () << ','
            << QFontInfo ( textFont ( 42, QFont::Bold ) ).family () << Qt::endl;
    qInfo ( "%s: %zu frames over %.2f ms CPU %.2f ms", qPrintable ( name ), app.frames.size (), wall, used );
}

void verifyBackdrop ()
{
    Atmosphere sky;
    const auto art = artwork ();
    sky.setSource ( art, 1, true );
    const auto render = [] ( Atmosphere& sky, int frame, qreal dpr, QSize logical )
    {
        QImage image ( logical * dpr, QImage::Format_RGB32 );
        image.setDevicePixelRatio ( dpr );
        image.fill ( Qt::black );
        QPainter p ( &image );
        sky.paint ( p, QRect ( QPoint (), logical ), frame / 12., false );
        p.end ();
        return image;
    };
    int  delta   = 0;
    auto compare = [ & ] ( int theme, int frame, qreal dpr, QSize logical )
    {
        auto       image = render ( sky, frame, dpr, logical );
        Atmosphere fresh;
        fresh.setSource ( art, theme, true );
        const auto expected = render ( fresh, frame, dpr, logical );
        for ( int y = 0; y < image.height (); ++y )
        {
            auto *a = image.constScanLine ( y ), *b = expected.constScanLine ( y );
            for ( int x = 0; x < 4 * image.width (); ++x )
                delta = qMax ( delta, qAbs ( a[ x ] - b[ x ] ) );
        }
        if ( delta > 2 )
            qFatal ( "Backdrop did not match direct render, maximum channel error %d", delta );
        return image;
    };
    const auto start = compare ( 1, 24, 1.5, { 960, 640 } );
    waitFor ( 90 );
    if ( start == compare ( 1, 25, 1.5, { 960, 640 } ) )
        qFatal ( "Ambient animation stopped" );
    compare ( 1, 25, 2., { 960, 640 } );
    waitFor ( 90 );
    compare ( 1, 26, 2., { 640, 400 } );
    sky.setSource ( art, 3, true );
    compare ( 3, 27, 1., { 720, 540 } );
    qInfo ( "Animation, resize, DPR and theme checks passed. Max channel error %d", delta );
}
} // namespace

int main ( int argc, char** argv )
{
    QStandardPaths::setTestModeEnabled ( true );
    Probe app ( argc, argv );
    app.setOrganizationName ( "AstraProbe" );
    app.setApplicationName ( "LyricSmooth" );
    app.setQuitOnLastWindowClosed ( false );
    applyPalette ();
    const QStringList args = app.arguments ();
    if ( args.size () < 2 )
        qFatal ( "Usage: AstraLyricSmoothProbe OUTPUT_DIRECTORY [SCENE...]" );
    QDir out ( args.at ( 1 ) );
    if ( !out.mkpath ( "." ) )
        qFatal ( "Cannot create output folder" );
    QFile summary ( out.filePath ( "summary.csv" ) );
    if ( !summary.open ( QIODevice::WriteOnly ) )
        qFatal ( "Cannot open summary" );
    QTextStream s ( &summary );
    s << "scenario,width,height,dpr,hz,wall_ms,cpu_ms,frames,font\n";
    for (
        const auto& [ name, duration ] : std::initializer_list<std::pair<QString, int>>{
            { "paused", 1300 },
            { "ambient", 2200 },
            { "word", 3400 },
            { "transition", 4100 },
            { "wrap", 3850 },
            { "tall", 3800 },
            { "large", 4100 }
        }
    )
        if ( args.size () == 2 || args.mid ( 2 ).contains ( name ) )
            scene ( app, out, name, duration, s );
    if ( args.size () == 2 || args.mid ( 2 ).contains ( "backdrop" ) )
        verifyBackdrop ();
    return 0;
}
