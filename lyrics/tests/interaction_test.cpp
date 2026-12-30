#include "searchview.h"
#include "window.h"

#include <algorithm>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScopeGuard>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
using namespace Lyrics;

class PaintTrace final : public QObject
{
public:
    QElapsedTimer time;
    QList<qint64> stamps;
    bool          eventFilter ( QObject*, QEvent* event ) override
    {
        if ( event->type () == QEvent::Paint )
            stamps.push_back ( time.nsecsElapsed () );
        return false;
    }
    void start ()
    {
        stamps.clear ();
        time.start ();
    }
};

class LyricInteractionTest final : public QObject
{
    Q_OBJECT
    QTemporaryDir           temporary;
    QString                 captures = qEnvironmentVariable ( "ASTRA_LYRICS_CAPTURE" );
    std::unique_ptr<Window> main;
    QJsonObject             stats;
    QImage                  libraryArt;
    // A single test-only contact sheet. Round each cell separately, then
    // leave two source pixels at the joins so adjacent photos never bleed.
    QImage tile ( int n ) const
    {
        const int width = libraryArt.width ();
        const int side  = width / 4 - 4;
        return libraryArt.copy ( ( n % 4 ) * width / 4 + 2, ( n / 4 ) * width / 4 + 2, side, side );
    }
    QImage artistImage ( int i ) const
    {
        return tile ( i < 8 ? i : i + 6 );
    }
    QImage albumImage ( int i ) const
    {
        if ( i == 0 )
            return Playback::sampleCover ();
        return tile ( i == 9 ? 5 : i + 7 );
    }
    QWidget* component ( const QString& name ) const
    {
        return main->findChild<QWidget*> ( name );
    }
    void snapshot ( QWidget& widget, const QString& name )
    {
        if ( captures.isEmpty () )
            return;
        QCoreApplication::processEvents ();
        auto pix = widget.grab ();
        QVERIFY ( !pix.isNull () );
        QVERIFY ( pix.save ( QDir ( captures ).filePath ( name + ".png" ) ) );
    }
    void click ( const QString& name )
    {
        auto* b = component ( name );
        QVERIFY2 ( b, qPrintable ( name ) );
        QVERIFY2 ( b->isVisible (), qPrintable ( name + " hidden" ) );
        QVERIFY2 ( b->isEnabled (), qPrintable ( name + " disabled" ) );
        QTest::mouseClick ( b, Qt::LeftButton );
        QCoreApplication::processEvents ();
    }
    void write ( const QString& name, const QByteArray& data )
    {
        QFile file ( temporary.filePath ( name ) );
        QVERIFY ( file.open ( QIODevice::WriteOnly ) );
        QCOMPARE ( file.write ( data ), data.size () );
    }
    static void processFor ( int ms )
    {
        QEventLoop loop;
        QTimer     timer;
        timer.setTimerType ( Qt::PreciseTimer );
        timer.setSingleShot ( true );
        QObject::connect ( &timer, &QTimer::timeout, &loop, &QEventLoop::quit );
        timer.start ( ms );
        loop.exec ();
    }
private slots:
    void initTestCase ()
    {
        QVERIFY ( temporary.isValid () );
        QVERIFY ( libraryArt.load ( QFINDTESTDATA ( "library-art.png" ) ) );
        QCOMPARE ( libraryArt.width (), libraryArt.height () );
        if ( !captures.isEmpty () )
            QVERIFY ( QDir ().mkpath ( captures ) );
        QCoreApplication::setApplicationName ( "AstraLyricsInteractionTest" );
        QCoreApplication::setOrganizationName ( "AstraSuiteTests" );
        QApplication::setWindowIcon ( QIcon ( ":/astra/app.png" ) );
        QSettings initial ( temporary.filePath ( "ui.ini" ), QSettings::IniFormat );
        initial.setValue ( "lyrics/folder", temporary.path () );
        initial.sync ();
        PaintTrace trace;
        trace.start ();
        applyPalette ();
        stats[ "paletteReadyMs" ]      = trace.time.nsecsElapsed () / 1e6;
        main                           = std::make_unique<Window> ( temporary.filePath ( "ui.ini" ) );
        stats[ "windowConstructedMs" ] = trace.time.nsecsElapsed () / 1e6;
        main->setAttribute ( Qt::WA_ShowWithoutActivating );
        main->installEventFilter ( &trace );
        main->resize ( 1150, 754 );
        main->show ();
        stats[ "showReturnedMs" ] = trace.time.nsecsElapsed () / 1e6;
        QVERIFY ( QTest::qWaitForWindowExposed ( main.get () ) );
        QTRY_VERIFY ( !trace.stamps.isEmpty () );
        stats[ "firstPaintMs" ]     = trace.stamps.first () / 1e6;
        stats[ "devicePixelRatio" ] = main->devicePixelRatioF ();
        stats[ "screenHz" ]         = main->screen ()->refreshRate ();
        stats[ "platform" ]         = QGuiApplication::platformName ();
        stats[ "qt" ]               = qVersion ();
        stats[ "width" ]            = main->width ();
        stats[ "height" ]           = main->height ();
        QVERIFY ( component ( "library" )->isVisible () );
        QVERIFY ( component ( "homeAction" )->isVisible () );
        snapshot ( *main, "01-home" );
    }
    void queueAndAlbums ()
    {
        // Keep the real client unauthenticated. Only inject responses into the view.
        auto       original = std::move ( main );
        const auto restore  = qScopeGuard (
            [ & ]
            {
                main = std::move ( original );
            }
        );
        main = std::make_unique<Window> ( temporary.filePath ( "catalog.ini" ) );
        main->resize ( 1150, 754 );
        main->show ();
        QVERIFY ( QTest::qWaitForWindowExposed ( main.get () ) );
        auto* api     = main->transport ().connection ().spotify ();
        auto* library = main->findChild<Library*> ();
        auto* rows    = main->findChild<QListWidget*> ( "libraryResults" );
        auto* scope   = main->findChild<QComboBox*> ( "searchScope" );
        auto* field   = main->findChild<QLineEdit*> ( "searchQuery" );
        auto* status  = main->findChild<QLabel*> ( "libraryStatus" );
        QVERIFY ( api && library && rows && scope && field && status );
        QVERIFY ( !api->connected () && !main->transport ().connection ().isEnabled () );
        main->activateWindow ();
        QVERIFY ( QTest::qWaitForWindowActive ( main.get () ) );
        click ( "queue" );
        QCOMPARE ( library->page (), Library::Page::Queue );
        QVERIFY ( component ( "resultsAccount" )->isVisible () );
        QVERIFY ( !component ( "addToQueue" )->isVisible () );
        snapshot ( *main, "15-queue-offline" );
        click ( "back" );
        QCOMPARE ( library->page (), Library::Page::Home );
        api->connectionChanged ( true );
        const QString     id    = QString ( 22, 'A' );
        const QString     album = "spotify:album:" + id;
        const QString     cover = "fixture:art";
        const auto        art   = Playback::sampleCover ();
        const QStringList titles{
            "潮汐来信",
            "沿海公路",
            "夜色将至",
            "岛屿以北",
            "玻璃渡船",
            "深蓝航线",
            "晨雾",
            "月光车站",
            "潮间带",
            "最后一盏灯"
        };
        const QStringList      bands{ "Astra Studio", "Sea Glass", "北岬", "Echoes", "晚灯" };
        QHash<QString, QImage> artwork{ { cover, art } };
        SpotifyPage            records, music;
        for ( int i = 0; i < 10; ++i )
        {
            const auto    key   = QString::number ( i + 1 ).rightJustified ( 22, '0' );
            const QString image = i == 0 ? cover : "fixture:" + key;
            if ( i > 0 )
                artwork.insert ( image, albumImage ( i ) );
            SpotifyItem
                song{ titles[ i ], "Astra Studio", "潮间带", "spotify:track:" + key, image, 124000 + i * 11100 };
            song.albumUri = album;
            song.position = i;
            song.playable = i != 4;
            music.items << song;
            records.items << SpotifyItem{ titles[ i ], "Astra Studio", {}, "spotify:album:" + key, image };
        }
        music.total        = 10;
        records.nextOffset = 10;
        records.total      = 14;
        auto deliver       = [ & ] ( const SpotifyPage& page )
        {
            api->pageReady ( page );
            for ( auto it = artwork.cbegin (); it != artwork.cend (); ++it )
                api->coverReady ( it.key (), it.value () );
            QCoreApplication::processEvents ();
        };
        auto browse = [ & ] ( const QString& name )
        {
            const QSignalBlocker offline ( api );
            click ( name );
        };
        click ( "nav1" );
        scope->setCurrentIndex ( 2 );
        field->setText ( "Astra Studio" );
        browse ( "searchSubmit" );
        deliver ( records );
        QCOMPARE ( rows->count (), 10 );
        QVERIFY ( component ( "nextPage" )->isEnabled () );
        QVERIFY ( !component ( "addToQueue" )->isVisible () );
        browse ( "saveAlbum" ); // The offline lookup failed. Retry and supply a known state.
        api->albumStatesReady ( { { records.items[ 0 ].uri, false } } );
        auto* save = main->findChild<QPushButton*> ( "saveAlbum" );
        QVERIFY ( save && save->text ().contains ( "收藏专辑" ) );
        browse ( "saveAlbum" );
        QVERIFY ( !save->isEnabled () );
        api->albumSaveFinished ( records.items[ 0 ].uri, true, {} );
        QVERIFY ( save->isChecked () && save->isEnabled () );
        if ( auto* toast = component ( "timingNotice" ) )
            toast->hide ();
        snapshot ( *library, "16-album-search" );
        browse ( "nextPage" );
        deliver ( { records.items.mid ( 0, 4 ), -1, 14 } );
        QVERIFY ( !component ( "nextPage" )->isEnabled () );
        QVERIFY ( status->text ().contains ( "11" ) );
        browse ( "previousPage" );
        deliver ( records );
        rows->setCurrentRow ( 8 );
        rows->scrollToItem ( rows->currentItem () );
        QCoreApplication::processEvents ();
        const int scroll = rows->verticalScrollBar ()->value ();
        QVERIFY ( scroll > 0 );
        browse ( "openResult" );
        QCOMPARE ( library->page (), Library::Page::Album );
        QVERIFY ( component ( "playCollection" )->isVisible () );
        deliver ( music );
        browse ( "saveCollection" );
        api->albumStatesReady ( { { records.items[ 8 ].uri, false } } );
        QVERIFY ( component ( "addToQueue" )->isEnabled () );
        QVERIFY ( !component ( "showAlbum" )->isVisible () );
        snapshot ( *library, "17-album" );
        rows->setCurrentRow ( 4 );
        QVERIFY ( !component ( "addToQueue" )->isEnabled () );
        QVERIFY ( !component ( "openResult" )->isEnabled () );
        rows->setCurrentRow ( 2 );
        QTest::keyClick ( main.get (), Qt::Key_Left, Qt::AltModifier );
        QCOMPARE ( library->page (), Library::Page::Search );
        QCOMPARE ( scope->currentIndex (), 2 );
        QCOMPARE ( field->text (), "Astra Studio" );
        QCOMPARE ( rows->currentRow (), 8 );
        QCOMPARE ( rows->verticalScrollBar ()->value (), scroll );
        QTest::keyClick ( main.get (), Qt::Key_K, Qt::ControlModifier );
        QCOMPARE ( scope->currentIndex (), 2 );
        QCOMPARE ( field->selectedText (), "Astra Studio" );
        {
            const QSignalBlocker offline ( api );
            QTest::keyClick ( main.get (), Qt::Key_J, Qt::ControlModifier );
        }
        QCOMPARE ( library->page (), Library::Page::Queue );
        SpotifyPage queue = music;
        queue.current     = music.items.first ();
        queue.items.removeFirst ();
        for ( int i = 0; i < queue.items.size (); ++i )
        {
            queue.items[ i ].artist = bands[ ( i + 1 ) % bands.size () ];
            queue.items[ i ].album  = titles[ ( i + 5 ) % titles.size () ];
        }
        queue.items.append ( queue.items.first () );
        deliver ( queue );
        QEvent leave ( QEvent::Leave );
        QCoreApplication::sendEvent ( rows->viewport (), &leave );
        QCOMPARE ( rows->count (), 10 );
        QVERIFY ( status->text ().contains ( "正在播放" ) );
        QVERIFY ( component ( "showAlbum" )->isVisible () );
        snapshot ( *library, "18-queue" );
        QSignalSpy failed ( api, &SpotifyClient::errorOccurred );
        rows->setFocus ();
        QTest::keyClick ( rows, Qt::Key_Return, Qt::ControlModifier );
        QCOMPARE ( failed.count (), 1 );
        QVERIFY ( !main->transport ().connection ().isEnabled () );
        if ( auto* toast = component ( "timingNotice" ) )
            toast->hide ();
        main->resize ( 390, 570 );
        QCoreApplication::processEvents ();
        QVERIFY ( !component ( "showAlbum" )->geometry ().intersects ( component ( "addToQueue" )->geometry () ) );
        QVERIFY ( component ( "openResult" )->geometry ().right () < library->width () );
        snapshot ( *library, "19-queue-narrow" );
        rows->setCurrentRow ( 2 );
        browse ( "showAlbum" );
        deliver ( music );
        QCOMPARE ( library->page (), Library::Page::Album );
        snapshot ( *library, "20-album-narrow" );
        click ( "back" );
        QCOMPARE ( library->page (), Library::Page::Queue );
        QCOMPARE ( rows->currentRow (), 2 );
        browse ( "refreshList" );
        api->pageFailed ( QStringLiteral ( "设备暂不可用" ) );
        QCOMPARE ( status->text (), QStringLiteral ( "设备暂不可用" ) );
        QVERIFY ( component ( "refreshList" )->isEnabled () );
        click ( "back" );
        QCOMPARE ( library->page (), Library::Page::Search );
        QCOMPARE ( rows->currentRow (), 8 );
        for ( auto it = artwork.cbegin (); it != artwork.cend (); ++it )
            api->coverReady ( it.key (), it.value () );
        QCoreApplication::processEvents ();
        QVERIFY ( rows->viewport ()->rect ().contains ( rows->visualItemRect ( rows->currentItem () ).center () ) );
        snapshot ( *main, "21-search-narrow" );
        main->resize ( 1150, 754 );
        browse ( "nav2" );
        deliver ( { { SpotifyItem{ "晨间漫步", "Astra Studio", {}, "spotify:playlist:" + id, cover } } } );
        browse ( "openResult" );
        deliver ( music );
        QCOMPARE ( library->page (), Library::Page::Playlist );
        QVERIFY ( component ( "playCollection" )->isEnabled () );
        QVERIFY ( component ( "showAlbum" )->isVisible () );
        api->connectionChanged ( false );
        QCOMPARE ( rows->count (), 0 );
        QVERIFY ( !component ( "playCollection" )->isVisible () );
        api->pageReady ( music );
        QCOMPARE ( rows->count (), 0 );
        click ( "back" );
        QCOMPARE ( library->page (), Library::Page::Home );
        QVERIFY ( !api->connected () && !main->transport ().connection ().isEnabled () );
    }
    void searchDraftShortcuts ()
    {
        QSettings options ( temporary.filePath ( "search-draft.ini" ), QSettings::IniFormat );
        options.setValue ( "lyrics/manualSources", QString () );
        options.sync ();
        Window win ( options.fileName () );
        win.resize ( 1150, 754 );
        win.show ();
        win.activateWindow ();
        QVERIFY ( QTest::qWaitForWindowActive ( &win ) );
        auto* library = win.findChild<Library*> ();
        auto* field   = win.findChild<QLineEdit*> ( "searchQuery" );
        auto* global  = win.findChild<QLineEdit*> ( "globalSearch" );
        auto* scope   = win.findChild<QComboBox*> ( "searchScope" );
        auto* sources = win.findChild<Sources*> ( "searchSources" );
        auto& play    = win.transport ();
        QVERIFY ( library && field && global && scope && sources );
        QVERIFY ( !play.connection ().isEnabled () && !play.connection ().spotify ()->connected () );
        QVERIFY ( sources->order ().isEmpty () );
        auto* clear = global->findChild<QAbstractButton*> ( "clearSearch" );
        auto* erase = field->findChild<QAbstractButton*> ( "clearSearch" );
        QVERIFY ( clear && erase && !clear->isVisible () );
        QTest::keyClick ( &win, Qt::Key_K, Qt::ControlModifier );
        QVERIFY ( global->hasFocus () );
        QTest::keyClicks ( global, "65" );
        QCOMPARE ( global->text (), "65" );
        QCOMPARE ( library->page (), Library::Page::Home );
        QVERIFY ( clear->isVisible () && clear->width () >= 26 && clear->height () >= 26 );
        QTest::keyClick ( global, Qt::Key_Tab );
        QVERIFY ( clear->hasFocus () );
        QTest::keyClick ( clear, Qt::Key_Return );
        QVERIFY ( global->hasFocus () && global->text ().isEmpty () && !clear->isVisible () );
        QCOMPARE ( library->page (), Library::Page::Home );
        QTest::keyClick ( global, Qt::Key_Z, Qt::ControlModifier );
        QCOMPARE ( global->text (), "65" );
        const QString draft  = QStringLiteral ( "  山谷列车 65 / 南岸  " );
        constexpr int tabs[] = { AllMusic, Songs, Artists, Albums, LyricSearch, PlaylistSearch };
        for ( int index : { 5, 4, 0, 1, 2, 3 } )
        {
            QTest::keyClick ( &win, Qt::Key_K, Qt::ControlModifier );
            QVERIFY ( global->hasFocus () );
            global->setText ( draft );
            global->setCursorPosition ( 4 );
            if ( index == 1 )
                global->setSelection ( 8, -3 );
            if ( index == 5 )
                snapshot ( win, "draft-toolbar" );
            const auto selected = global->selectedText ();
            const int  caret    = global->cursorPosition ();
            QTest::keyClick ( global, Qt::Key ( Qt::Key_1 + index ), Qt::AltModifier );
            QCOMPARE ( library->page (), Library::Page::Search );
            QCOMPARE ( scope->currentIndex (), tabs[ index ] );
            QVERIFY ( field->hasFocus () && erase->isVisible () );
            QCOMPARE ( field->text (), draft );
            QCOMPARE ( field->cursorPosition (), caret );
            QCOMPARE ( field->selectedText (), selected );
            QCOMPARE ( sources->isVisible (), tabs[ index ] == LyricSearch );
            QVERIFY ( !play.playing () );
            if ( index == 5 )
            {
                QTest::keyClick ( field, Qt::Key_5, Qt::AltModifier );
                QCOMPARE ( scope->currentIndex (), LyricSearch );
                QCOMPARE ( field->text (), draft );
                QTest::keyClick ( field, Qt::Key_6, Qt::AltModifier );
                QCOMPARE ( scope->currentIndex (), PlaylistSearch );
                QCOMPARE ( field->text (), draft );
                snapshot ( win, "draft-playlists" );
            }
            QTest::keyClick ( field, Qt::Key_Left, Qt::AltModifier );
            QCOMPARE ( library->page (), Library::Page::Home );
            QCOMPARE ( global->text (), draft );
        }
        win.resize ( 390, 748 );
        QTest::keyClick ( &win, Qt::Key_K, Qt::ControlModifier );
        QVERIFY ( field->hasFocus () && !global->isVisible () );
        field->setText ( draft );
        QTest::keyClick ( field, Qt::Key_6, Qt::AltModifier );
        QCOMPARE ( scope->currentIndex (), PlaylistSearch );
        QCOMPARE ( field->text (), draft );
        QVERIFY ( field->rect ().contains ( erase->geometry () ) );
        QTest::keyClick ( field, Qt::Key_Tab );
        QVERIFY ( erase->hasFocus () );
        snapshot ( win, "draft-clear-focus" );
        QSignalSpy edits ( field, &QLineEdit::textEdited );
        QTest::keyClick ( erase, Qt::Key_Space );
        QCOMPARE ( edits.count (), 1 );
        QVERIFY ( field->text ().isEmpty () && !erase->isVisible () && field->hasFocus () );
        QTest::keyClick ( field, Qt::Key_Z, Qt::ControlModifier );
        QCOMPARE ( field->text (), draft );
        win.resize ( 390, 460 );
        QCoreApplication::processEvents ();
        QVERIFY ( scope->isVisible () && field->rect ().contains ( erase->geometry () ) );
        QTest::keyClick ( field, Qt::Key_5, Qt::AltModifier );
        QCOMPARE ( scope->currentIndex (), LyricSearch );
        QCOMPARE ( field->text (), draft );
        snapshot ( win, "draft-menu" );
        scope->setFocus ();
        QVERIFY ( erase->isVisible () );
        QCOMPARE ( field->childAt ( erase->pos () + QPoint ( 2, 3 ) ), erase );
        QTest::mouseClick ( erase, Qt::LeftButton, Qt::NoModifier, QPoint ( 2, 3 ) );
        QVERIFY ( field->text ().isEmpty () && !erase->isVisible () && field->hasFocus () );
        for ( int index = 0; index < int ( std::size ( tabs ) ); ++index )
        {
            QTest::keyClick ( field, Qt::Key ( Qt::Key_1 + index ), Qt::AltModifier );
            QCoreApplication::processEvents ();
            QCOMPARE ( scope->currentIndex (), tabs[ index ] );
            const int start = field->inputMethodQuery ( Qt::ImCursorRectangle ).toRect ().x ();
            QVERIFY ( !field->placeholderText ().isEmpty () );
            QVERIFY ( field->fontMetrics ().horizontalAdvance ( field->placeholderText () ) <= erase->x () - start );
        }
        field->setText ( QStringLiteral ( "山谷列车 65 / 南岸" ) );
        QTest::keyClick ( field, Qt::Key_Home );
        QCoreApplication::processEvents ();
        const int start = field->inputMethodQuery ( Qt::ImCursorRectangle ).toRect ().x ();
        QTest::keyClick ( field, Qt::Key_End );
        QCoreApplication::processEvents ();
        const int end = field->inputMethodQuery ( Qt::ImCursorRectangle ).toRect ().x ();
        QVERIFY ( end < erase->x () );
        QCOMPARE ( field->cursorPositionAt ( QPoint ( start, field->height () / 2 ) ), 0 );
        QTest::keyClick ( field, Qt::Key_A, Qt::ControlModifier );
        QTest::keyClicks ( field, "654321" );
        QCOMPARE ( field->text (), "654321" );
        QVERIFY ( !play.playing () && !play.connection ().isEnabled () );
        // Links remain editable on a category change. Only Enter opens details.
        win.resize ( 1150, 754 );
        QTest::keyClick ( field, Qt::Key_Left, Qt::AltModifier );
        QTest::keyClick ( &win, Qt::Key_K, Qt::ControlModifier );
        const auto link = "https://open.spotify.com/track/" + QString ( 22, 'T' ) + "?si=test-marker";
        global->setText ( link );
        QTest::keyClick ( global, Qt::Key_5, Qt::AltModifier );
        QCOMPARE ( field->text (), link );
        QCOMPARE ( library->page (), Library::Page::Search );
        QTest::keyClick ( field, Qt::Key_Return );
        QCOMPARE ( library->page (), Library::Page::Shared );
        QVERIFY ( field->text ().isEmpty () && global->text ().isEmpty () && !global->isUndoAvailable () );
        QVERIFY ( !play.playing () && !play.connection ().isEnabled () );
    }
    void spotifyShares ()
    {
        Window win ( temporary.filePath ( "share.ini" ) );
        win.resize ( 1190, 765 );
        win.show ();
        win.activateWindow ();
        QVERIFY ( QTest::qWaitForWindowActive ( &win ) );
        auto& play    = win.transport ();
        auto* api     = play.connection ().spotify ();
        auto* library = win.findChild<Library*> ();
        auto* field   = win.findChild<QLineEdit*> ( "searchQuery" );
        auto* global  = win.findChild<QLineEdit*> ( "globalSearch" );
        auto* list    = win.findChild<QListWidget*> ( "libraryResults" );
        auto* status  = win.findChild<QLabel*> ( "libraryStatus" );
        auto* title   = win.findChild<QLabel*> ( "libraryTitle" );
        auto  button  = [ & ] ( const char* name )
        {
            return win.findChild<QPushButton*> ( name );
        };
        QVERIFY ( api && library && field && global && list && status && title );
        QVERIFY ( !play.connection ().isEnabled () && !api->connected () );
        const QString id ( 22, 'T' );
        const QString url         = "https://open.spotify.com/intl-zh-TW/track/" + id + "?si=test-secret#ref";
        const QString albumUri    = "spotify:album:" + QString ( 22, 'A' );
        const QString artistUri   = "spotify:artist:" + QString ( 22, 'B' );
        const QString playlistUri = "spotify:playlist:" + QString ( 22, 'P' );
        SpotifyItem   song{ "灯火以北", "海上工作室", "入夜手记", "spotify:track:" + id, "fixture:share", 234000 };
        song.albumUri = albumUri;
        song.artists.append ( { song.artist, artistUri } );
        auto enter = [ & ] ( const QString& input )
        {
            QTest::keyClick ( &win, Qt::Key_K, Qt::ControlModifier );
            auto* current = global->isVisible () ? global : field;
            QTRY_VERIFY ( current->hasFocus () );
            current->setText ( input );
            // Supply synthetic responses manually. There is no authenticated client or playback service.
            const QSignalBlocker blocked ( api );
            QTest::keyClick ( current, Qt::Key_Return );
            QCoreApplication::processEvents ();
        };
        auto back = [ & ]
        {
            QTest::keyClick ( &win, Qt::Key_Left, Qt::AltModifier );
        };
        enter ( url );
        QCOMPARE ( library->page (), Library::Page::Shared );
        QVERIFY ( button ( "resultsAccount" )->isVisible () );
        QVERIFY ( !button ( "openResult" )->isVisible () );
        QVERIFY ( !global->text ().contains ( "test-secret" ) );
        snapshot ( win, "link-offline" );
        back ();
        QCOMPARE ( library->page (), Library::Page::Home );
        api->connectionChanged ( true );
        enter ( url );
        QCOMPARE ( library->page (), Library::Page::Shared );
        auto other = song;
        other.uri  = "spotify:track:" + QString ( 22, 'Y' );
        api->shareReady ( other, {} );
        QCOMPARE ( list->count (), 0 );
        api->shareReady ( song, {} );
        api->coverReady ( song.imageUrl, Playback::sampleCover () );
        QCOMPARE ( list->count (), 1 );
        QVERIFY ( list->currentItem ()->text ().contains ( song.title ) );
        QVERIFY ( button ( "openResult" )->isEnabled () );
        QVERIFY ( button ( "addToQueue" )->isVisible () );
        QVERIFY ( button ( "playlistAdd" )->isVisible () );
        QVERIFY ( button ( "showAlbum" )->isVisible () );
        QVERIFY ( button ( "showArtist" )->isVisible () );
        QSignalSpy activated ( list, &QListWidget::itemActivated );
        QKeyEvent  held ( QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, {}, true );
        QCoreApplication::sendEvent ( list, &held );
        QCOMPARE ( activated.size (), 0 );
        QVERIFY ( !play.connection ().isEnabled () );
        snapshot ( win, "link-track" );
        win.resize ( 390, 460 );
        processFor ( 40 );
        QVERIFY ( list->viewport ()->rect ().contains ( list->visualItemRect ( list->currentItem () ) ) );
        snapshot ( win, "link-track-compact" );
        win.resize ( 448, 756 );
        processFor ( 40 );
        snapshot ( win, "link-track-portrait" );
        {
            const QSignalBlocker blocked ( api );
            QTest::mouseClick ( button ( "showAlbum" ), Qt::LeftButton );
        }
        QCOMPARE ( library->page (), Library::Page::Album );
        api->pageReady ( { { song } } );
        back ();
        QCOMPARE ( library->page (), Library::Page::Shared );
        QCOMPARE ( list->count (), 1 );
        QVERIFY ( list->currentItem ()->text ().contains ( song.title ) );
        win.resize ( 390, 460 );
        enter ( albumUri );
        api->shareReady ( { song.album, song.artist, {}, albumUri, {} }, { { song } } );
        QCOMPARE ( library->page (), Library::Page::Album );
        QCOMPARE ( list->count (), 1 );
        QCOMPARE ( title->toolTip (), song.album );
        snapshot ( win, "link-album" );
        back ();
        QCOMPARE ( library->page (), Library::Page::Search );
        QVERIFY ( !field->text ().contains ( albumUri ) );
        enter ( artistUri );
        api->shareReady ( { song.artist, {}, {}, artistUri, {} }, {} );
        QCOMPARE ( library->page (), Library::Page::Artist );
        QCOMPARE ( title->toolTip (), song.artist );
        enter ( playlistUri );
        api->shareReady ( { "晚风精选", {}, {}, playlistUri, {} }, {} );
        QCOMPARE ( library->page (), Library::Page::Playlist );
        QCOMPARE ( title->toolTip (), "晚风精选" );
        enter ( "https://open.spotify.com.example.org/track/" + id );
        QCOMPARE ( library->page (), Library::Page::Search );
        QVERIFY ( status->text ().contains ( "open.spotify.com" ) );
        snapshot ( win, "link-invalid" );
        enter ( song.uri );
        api->pageFailed ( "无法打开该链接" );
        QVERIFY ( status->text ().contains ( "无法打开" ) );
        QVERIFY ( !button ( "openResult" )->isVisible () );
        {
            const QSignalBlocker blocked ( api );
            QTest::mouseClick ( button ( "refreshList" ), Qt::LeftButton );
        }
        song.playable = false;
        api->shareReady ( song, {} );
        QVERIFY ( !button ( "openResult" )->isEnabled () );
        QVERIFY ( !button ( "addToQueue" )->isEnabled () );
        QVERIFY ( !play.connection ().isEnabled () );
        snapshot ( win, "link-unavailable" );
        api->connectionChanged ( false );
        QCOMPARE ( library->page (), Library::Page::Home );
        QCOMPARE ( list->count (), 0 );
    }
    void mixedSearch ()
    {
        auto       original = std::move ( main );
        const auto restore  = qScopeGuard (
            [ & ]
            {
                main = std::move ( original );
            }
        );
        main = std::make_unique<Window> ( temporary.filePath ( "mixed.ini" ) );
        main->resize ( 1280, 856 );
        main->show ();
        QVERIFY ( QTest::qWaitForWindowExposed ( main.get () ) );
        main->activateWindow ();
        QVERIFY ( QTest::qWaitForWindowActive ( main.get () ) );
        auto* api     = main->transport ().connection ().spotify ();
        auto* library = main->findChild<Library*> ();
        auto* field   = main->findChild<QLineEdit*> ( "searchQuery" );
        auto* global  = main->findChild<QLineEdit*> ( "globalSearch" );
        auto* rows    = main->findChild<QListWidget*> ( "libraryResults" );
        auto* scope   = main->findChild<QComboBox*> ( "searchScope" );
        QVERIFY ( !api->connected () && !main->transport ().connection ().isEnabled () );
        QVERIFY ( library && field && global && rows && scope );
        QVERIFY ( !component ( "searchOverview" ) );
        click ( "nav1" );
        QVERIFY ( component ( "searchConnect" )->isVisible () );
        snapshot ( *main, "35-search-offline" );
        click ( "searchInstead" );
        QVERIFY ( component ( "searchSources" )->isVisible () );
        click ( "nav0" );
        // Only view state and in-memory data are provided. No client tokens,
        // real cover URLs, playback service or lyric providers are used.
        api->connectionChanged ( true );
        QSignalSpy rejected ( api, &SpotifyClient::pageFailed );
        auto       guardedClick = [ & ] ( const QString& name )
        {
            const QSignalBlocker offline ( api );
            click ( name );
        };
        SpotifyOverview        data;
        QHash<QString, QImage> covers;
        const QStringList      names = {
            "潮汐研究所",
            "潮汐边界",
            "潮汐航线",
            "落日潮汐",
            "午夜观测站",
            "银蓝海岸",
            "潮汐计划",
            "候鸟",
            "雾岛电台",
            "潮汐与风"
        };
        const QStringList titles = {
            "潮汐来信",
            "在潮汐之前",
            "潮汐以北",
            "夏末航行",
            "潮汐之间",
            "离岸五公里",
            "无人岛屿",
            "漫游指北",
            "星光落进海底",
            "海边的灯"
        };
        auto art = [ & ] ( int i )
        {
            const QString url = "fixture:cover/" + QString::number ( i );
            covers.insert ( url, i < 10 ? artistImage ( i ) : albumImage ( i - 10 ) );
            return url;
        };
        for ( int i = 0; i < 10; ++i )
        {
            const QString id ( 22, QChar ( 'A' + i ) );
            SpotifyItem   artist{ names[ i ], {}, {}, "spotify:artist:" + id, art ( i ) };
            SpotifyItem   record{ titles[ ( i + 3 ) % 10 ], names[ i ], {}, "spotify:album:" + id, art ( 10 + i ) };
            record.releaseDate = QString::number ( 2026 - i );
            record.albumType   = "album";
            record.artists     = { { artist.title, artist.uri } };
            SpotifyItem track{
                titles[ i ],
                names[ i ],
                record.title,
                "spotify:track:" + id,
                record.imageUrl,
                166000 + i * 13900
            };
            track.albumUri = record.uri;
            track.artists  = record.artists;
            data.artists.items << artist;
            data.albums.items << record;
            data.tracks.items << track;
        }
        data.tracks.total      = 14;
        data.tracks.nextOffset = 10;
        data.best              = data.artists.items.first ();
        auto sendArt           = [ & ]
        {
            for ( auto it = covers.cbegin (); it != covers.cend (); ++it )
                api->coverReady ( it.key (), it.value () );
            QCoreApplication::processEvents ();
        };
        global->setText ( "潮汐" );
        {
            const QSignalBlocker offline ( api );
            QTest::keyClick ( global, Qt::Key_Return );
        }
        auto* overview = main->findChild<SearchView*> ( "searchOverview" );
        QVERIFY ( overview );
        QCOMPARE ( scope->currentIndex (), AllMusic );
        QTest::keyClick ( field, Qt::Key_Return ); // duplicate submit while pending
        click ( "searchTracks" );
        click ( "searchAll" );
        QCOMPARE ( rejected.count (), 0 );
        api->pageReady ( data.tracks );
        QCOMPARE ( rows->count (), 0 );
        api->overviewReady ( data );
        sendArt ();
        QVERIFY ( overview->isVisible () && !rows->isVisible () );
        QVERIFY ( component ( "searchBest0" )->isVisible () && component ( "searchSong3" )->isVisible () );
        QVERIFY ( !component ( "searchSong4" )->isVisible () );
        field->deselect ();
        snapshot ( *main, "36-search-overview" );
        main->resize ( 405, 738 );
        QCoreApplication::processEvents ();
        QVERIFY ( component ( "searchAlbums" )->isVisible () && component ( "searchLyrics" )->isVisible () );
        QVERIFY ( overview->horizontalScrollBar ()->maximum () == 0 );
        QVERIFY ( !component ( "searchSong0" )->geometry ().intersects ( component ( "searchBest0" )->geometry () ) );
        snapshot ( *main, "37-search-narrow" );
        main->resize ( 390, 460 );
        QCoreApplication::processEvents ();
        QVERIFY ( scope->isVisible () && !component ( "searchTabs" )->isVisible () );
        QVERIFY ( field->width () > 125 );
        snapshot ( *main, "37-search-compact" );
        main->resize ( 1280, 856 );
        QCoreApplication::processEvents ();
        guardedClick ( "searchSong0Artist" );
        QCOMPARE ( library->page (), Library::Page::Artist );
        api->pageReady ( data.albums );
        click ( "back" );
        QVERIFY ( overview->isVisible () );
        QCOMPARE ( main->focusWidget (), component ( "searchSong0" ) );
        field->setFocus ();
        QTest::keyClick ( field, Qt::Key_Down );
        QCOMPARE ( main->focusWidget (), component ( "searchSong0" ) );
        QTest::keyClick ( main->focusWidget (), Qt::Key_Left );
        QCOMPARE ( main->focusWidget (), component ( "searchBest0" ) );
        QTest::keyClick ( main->focusWidget (), Qt::Key_Right );
        QCOMPARE ( main->focusWidget ()->objectName (), QStringLiteral ( "searchSong0" ) );
        QSignalSpy enqueued ( overview, &SearchView::queued );
        {
            const QSignalBlocker offline ( api );
            QTest::keyClick ( main->focusWidget (), Qt::Key_Return, Qt::ControlModifier );
        }
        QCOMPARE ( enqueued.count (), 1 );
        bool options = false;
        QTimer::singleShot (
            35,
            this,
            [ & ]
            {
                if ( auto* menu = qobject_cast<QMenu*> ( QApplication::activePopupWidget () ) )
                {
                    QStringList labels;
                    for ( const auto* action : menu->actions () )
                        labels << action->text ();
                    options = labels.contains ( "查找歌词" ) && labels.contains ( "加入播放队列" )
                           && labels.contains ( "查看艺人" );
                    menu->close ();
                }
            }
        );
        {
            const QSignalBlocker offline ( api );
            QTest::keyClick ( main->focusWidget (), Qt::Key_Menu );
        }
        QVERIFY ( options );
        QTest::keyClick ( main->focusWidget (), Qt::Key_End );
        const auto key = main->focusWidget ()->objectName ();
        QVERIFY ( key.startsWith ( "searchAlbum" ) );
        const int scroll = overview->verticalScrollBar ()->value ();
        QVERIFY ( scroll > 0 );
        snapshot ( *main, "38-search-shelves" );
        {
            const QSignalBlocker offline ( api );
            QTest::keyClick ( main->focusWidget (), Qt::Key_Return );
        }
        QCOMPARE ( library->page (), Library::Page::Album );
        api->pageReady ( data.tracks );
        click ( "back" );
        QCOMPARE ( library->page (), Library::Page::Search );
        QCOMPARE ( main->focusWidget ()->objectName (), key );
        QCOMPARE ( overview->verticalScrollBar ()->value (), scroll );
        QTest::keyClick ( main->focusWidget (), Qt::Key_Home );
        click ( "moreSongs" );
        QCOMPARE ( scope->currentIndex (), Songs );
        QCOMPARE ( rows->count (), 10 );
        QVERIFY ( component ( "addToQueue" )->isVisible () );
        rows->setCurrentRow ( 8 );
        const int rowScroll = rows->verticalScrollBar ()->value ();
        click ( "searchArtists" );
        QCOMPARE ( rows->count (), 10 );
        QVERIFY ( !component ( "addToQueue" )->isVisible () );
        sendArt ();
        snapshot ( *main, "39-search-artists" );
        QTest::keyClick ( rows, Qt::Key_2, Qt::AltModifier );
        QCOMPARE ( rows->currentRow (), 8 );
        QCOMPARE ( rows->verticalScrollBar ()->value (), rowScroll );
        guardedClick ( "nextPage" );
        api->pageReady ( { data.tracks.items.mid ( 0, 4 ), -1, 14 } );
        QCOMPARE ( rows->count (), 4 );
        click ( "searchAll" );
        click ( "searchTracks" );
        QCOMPARE ( rows->count (), 4 );
        click ( "previousPage" );
        QCOMPARE ( rows->count (), 10 );
        QTest::keyClick ( rows, Qt::Key_Tab, Qt::ControlModifier );
        QCOMPARE ( scope->currentIndex (), Artists );
        guardedClick ( "openResult" );
        QCOMPARE ( library->page (), Library::Page::Artist );
        api->pageReady ( data.albums );
        click ( "back" );
        QCOMPARE ( scope->currentIndex (), Artists );
        guardedClick ( "searchAlbums" );
        QVERIFY ( component ( "saveAlbum" )->isVisible () );
        rows->setCurrentRow ( 4 );
        click ( "nav0" );
        click ( "nav1" );
        QCOMPARE ( scope->currentIndex (), Albums );
        QCOMPARE ( rows->currentRow (), 4 );
        QCOMPARE ( rejected.count (), 0 ); // no extra page request on tab changes or return
        QTest::keyClick ( main.get (), Qt::Key_Left, Qt::AltModifier );
        QCOMPARE ( scope->currentIndex (), AllMusic );
        click ( "searchLyrics" );
        QVERIFY ( component ( "searchSources" )->isVisible () );
        QVERIFY ( !overview->isVisible () );
        api->overviewReady ( data );
        QVERIFY ( !overview->isVisible () );
        click ( "searchAll" );
        QVERIFY ( overview->isVisible () );
        field->selectAll ();
        QTest::keyClicks ( field, "abc" );
        QVERIFY ( !overview->isVisible () );
        guardedClick ( "searchSubmit" );
        QTest::keyClicks ( field, "d" );
        api->overviewReady ( data ); // old response after an edit
        QVERIFY ( !overview->isVisible () );
        guardedClick ( "searchSubmit" );
        api->overviewReady ( {} );
        QVERIFY ( !overview->isVisible () );
        QVERIFY ( component ( "libraryStatus" )->isVisible () );
        guardedClick ( "searchSubmit" );
        {
            const QSignalBlocker offline ( api );
            QTest::keyClick ( field, Qt::Key_F5 );
        }
        SpotifyOverview partial;
        partial.albums.items = data.albums.items.mid ( 0, 2 );
        api->overviewReady ( partial );
        sendArt ();
        QVERIFY ( overview->isVisible () );
        QVERIFY ( !component ( "searchBest0" ) );
        QVERIFY ( component ( "searchAlbum1" )->isVisible () );
        api->connectionChanged ( false );
        QVERIFY ( !overview->isVisible () && !component ( "searchAlbum1" ) );
        QVERIFY ( component ( "searchConnect" )->isVisible () );
        QVERIFY ( !api->connected () && !main->transport ().connection ().isEnabled () );
    }
    void playlistSearch ()
    {
        auto       original = std::move ( main );
        const auto restore  = qScopeGuard (
            [ & ]
            {
                main = std::move ( original );
            }
        );
        main = std::make_unique<Window> ( temporary.filePath ( "playlist-search.ini" ) );
        main->resize ( 1200, 834 );
        main->show ();
        main->activateWindow ();
        QVERIFY ( QTest::qWaitForWindowActive ( main.get () ) );
        auto* api     = main->transport ().connection ().spotify ();
        auto* library = main->findChild<Library*> ();
        auto* field   = main->findChild<QLineEdit*> ( "searchQuery" );
        auto* scope   = main->findChild<QComboBox*> ( "searchScope" );
        auto* rows    = main->findChild<QListWidget*> ( "libraryResults" );
        auto* status  = main->findChild<QLabel*> ( "libraryStatus" );
        QVERIFY ( library && field && scope && rows && status && !api->connected () );
        QVERIFY ( !main->transport ().connection ().isEnabled () );
        api->connectionChanged ( true );
        QSignalSpy failed ( api, &SpotifyClient::pageFailed );
        auto       request = [ & ] ( const QString& button )
        {
            const QSignalBlocker offline ( api );
            click ( button );
        };
        const QStringList titles{
            "慢车穿过群山",
            "周日早餐的爵士乐",
            "南岸夜跑 · 5 公里",
            "候鸟的迁徙地图",
            "小城放映厅",
            "窗台上的薄荷",
            "厨房里的老唱片",
            "纸上星河",
            "雨中骑行",
            "沉入深蓝"
        };
        const QStringList      owners{ "青柠", "白露电台", "小伍", "西风社", "镜头之外" };
        SpotifyOverview        data;
        QHash<QString, QImage> art;
        for ( int i = 0; i < titles.size (); ++i )
        {
            const auto url = "mock:playlist/" + QString::number ( i );
            const auto key = QString ( 22, QChar ( 'a' + i ) );
            art.insert ( url, albumImage ( i ) );
            SpotifyItem item{ titles[ i ], owners[ i % owners.size () ], {}, "spotify:playlist:" + key, url };
            item.trackCount = 32 + i * 7;
            data.playlists.items << item;
            if ( i < 3 )
                data.tracks.items << SpotifyItem{
                    QStringList{ "慢车到站", "南岸慢车", "山谷来信" }[ i ],
                    item.artist,
                    {},
                    "spotify:track:" + key,
                    "mock:playlist/" + QString::number ( 9 - i ),
                    178000 + i * 9070
                };
        }
        data.playlists.nextOffset = 10;
        data.playlists.total      = 12;
        data.best                 = data.playlists.items.first ();
        auto covers               = [ & ]
        {
            for ( auto it = art.cbegin (); it != art.cend (); ++it )
                api->coverReady ( it.key (), it.value () );
            QCoreApplication::processEvents ();
        };
        click ( "nav1" );
        field->setText ( "慢车" );
        request ( "searchSubmit" );
        click ( "searchPlaylists" ); // Reuse the pending mixed response.
        api->overviewReady ( data );
        QCOMPARE ( scope->currentIndex (), PlaylistSearch );
        QCOMPARE ( rows->count (), 10 );
        click ( "searchAll" );
        covers ();
        QVERIFY ( component ( "searchBest0" )->accessibleName ().contains ( "歌单" ) );
        QVERIFY ( component ( "searchPlaylist0" )->accessibleName ().contains ( "青柠" ) );
        QVERIFY ( component ( "morePlaylists" )->isVisible () );
        snapshot ( *main, "playlist-search-overview" );
        main->resize ( 390, 748 );
        QCoreApplication::processEvents ();
        auto* tabs = component ( "searchTabs" );
        QVERIFY ( tabs->isVisible () );
        for ( auto* tab : tabs->findChildren<QPushButton*> () )
            QVERIFY (
                tabs->rect ().contains ( tab->geometry () )
                && tab->width () > tab->fontMetrics ().horizontalAdvance ( tab->text () )
            );
        auto* overview = main->findChild<SearchView*> ( "searchOverview" );
        QVERIFY ( overview && !overview->horizontalScrollBar ()->maximum () );
        overview->verticalScrollBar ()->setValue ( overview->verticalScrollBar ()->maximum () );
        snapshot ( *main, "playlist-search-narrow" );
        request ( "searchPlaylist0" );
        QCOMPARE ( library->page (), Library::Page::Playlist );
        api->pageFailed ( "Spotify 未提供这份歌单的曲目。" );
        QVERIFY ( component ( "collectionLink" )->isVisible () && !component ( "playCollection" )->isVisible () );
        QVERIFY ( !component ( "playlistEdit" )->isVisible () && !component ( "playlistSearch" )->isVisible () );
        QCOMPARE ( status->text (), "Spotify 未提供这份歌单的曲目。" );
        main->resize ( 390, 460 );
        QCoreApplication::processEvents ();
        QVERIFY ( component ( "collectionLink" )->isVisible () );
        snapshot ( *main, "playlist-search-restricted" );
        request ( "refreshList" );
        api->pageReady ( { {}, -1, 0 } );
        QCOMPARE ( status->text (), "空歌单" );
        QVERIFY ( !component ( "playCollection" )->isVisible () );
        click ( "back" );
        QVERIFY ( overview->isVisible () );
        QVERIFY ( scope->isVisible () );
        QCOMPARE ( scope->itemText ( PlaylistSearch ), "歌单" );
        main->resize ( 390, 748 );
        QCoreApplication::processEvents ();
        click ( "morePlaylists" );
        QCOMPARE ( rows->count (), 10 );
        QVERIFY ( !component ( "addToQueue" )->isVisible () );
        covers ();
        snapshot ( *main, "playlist-search-grid" );
        QTest::keyClick ( rows, Qt::Key_5, Qt::AltModifier );
        QCOMPARE ( scope->currentIndex (), LyricSearch );
        QVERIFY ( component ( "searchSources" )->isVisible () );
        QTest::keyClick ( field, Qt::Key_6, Qt::AltModifier );
        QCOMPARE ( scope->currentIndex (), PlaylistSearch );
        QCOMPARE ( rows->count (), 10 );
        request ( "nextPage" );
        api->pageReady ( { data.playlists.items.mid ( 8 ), -1, 12 } );
        QCOMPARE ( rows->count (), 2 );
        rows->setCurrentRow ( 1 );
        request ( "openResult" );
        QCOMPARE ( library->page (), Library::Page::Playlist );
        api->pageReady ( data.tracks );
        QCOMPARE ( rows->count (), 3 );
        click ( "back" );
        QCOMPARE ( scope->currentIndex (), PlaylistSearch );
        QCOMPARE ( rows->currentRow (), 1 );
        QCOMPARE ( rows->count (), 2 );
        click ( "previousPage" );
        QCOMPARE ( rows->count (), 10 );
        QCOMPARE ( failed.count (), 1 ); // Only the explicit restriction signal.
        auto* clear = field->findChild<QAbstractButton*> ( "clearSearch" );
        QVERIFY ( clear && clear->isVisible () );
        QTest::mouseClick ( clear, Qt::LeftButton );
        QVERIFY ( field->hasFocus () && field->text ().isEmpty () && !clear->isVisible () );
        QCOMPARE ( rows->count (), 0 );
        field->selectAll ();
        QTest::keyClicks ( field, "new" );
        request ( "searchSubmit" );
        QTest::keyClicks ( field, "er" );
        api->pageReady ( data.playlists );
        QCOMPARE ( rows->count (), 0 );
        request ( "searchSubmit" );
        api->pageReady ( { {}, -1, 0 } );
        QVERIFY ( status->isVisible () && !component ( "openResult" )->isVisible () );
        QVERIFY ( !api->connected () );
    }
    void artistsAndLibrary ()
    {
        auto       original = std::move ( main );
        const auto restore  = qScopeGuard (
            [ & ]
            {
                main = std::move ( original );
            }
        );
        main = std::make_unique<Window> ( temporary.filePath ( "artists.ini" ) );
        main->resize ( 1150, 754 );
        main->show ();
        main->activateWindow ();
        QVERIFY ( QTest::qWaitForWindowActive ( main.get () ) );
        auto* api     = main->transport ().connection ().spotify ();
        auto* library = main->findChild<Library*> ();
        auto* rows    = main->findChild<QListWidget*> ( "libraryResults" );
        auto* scope   = main->findChild<QComboBox*> ( "searchScope" );
        auto* field   = main->findChild<QLineEdit*> ( "searchQuery" );
        auto* title   = main->findChild<QLabel*> ( "libraryTitle" );
        auto* status  = main->findChild<QLabel*> ( "libraryStatus" );
        QVERIFY ( api && library && rows && scope && field && title && status );
        QVERIFY ( !api->connected () && !main->transport ().connection ().isEnabled () );
        click ( "savedAlbums" );
        QCOMPARE ( library->page (), Library::Page::SavedAlbums );
        QVERIFY ( component ( "resultsAccount" )->isVisible () );
        QVERIFY ( !component ( "openResult" )->isVisible () );
        snapshot ( *main, "23-albums-offline" );
        click ( "back" );
        // Inject view state only. The actual client has no access token and never sends a request.
        api->connectionChanged ( true );
        const QStringList artists = {
            "北岬乐队",
            "North Pier",
            "向北飞行",
            "潮汐实验室",
            "April Maps",
            "月光车站",
            "梧桐",
            "灯塔计划",
            "Sea Glass",
            "群岛"
        };
        const QStringList albums = {
            "沿海公路",
            "抵达之前",
            "银色潮汐",
            "入海口",
            "北纬三十度",
            "星图",
            "远行的岛",
            "时差",
            "留给夏天的信",
            "夜航"
        };
        QHash<QString, QImage> art;
        SpotifyPage            people, records, music;
        auto                   key = [] ( int n )
        {
            return QString::number ( n ).rightJustified ( 22, '0' );
        };
        const auto primary = "spotify:artist:" + key ( 1 );
        const auto guest   = "spotify:artist:" + key ( 2 );
        for ( int i = 0; i < 10; ++i )
        {
            const QString photo = "fixture:portrait" + key ( i + 1 ), image = "fixture:album" + key ( i + 1 );
            art.insert ( photo, artistImage ( i == 0 ? 1 : i == 1 ? 0 : i ) );
            art.insert ( image, albumImage ( i ) );
            people.items << SpotifyItem{ artists[ i ], {}, {}, "spotify:artist:" + key ( i + 1 ), photo };
            SpotifyItem album{ albums[ i ], artists[ 0 ], {}, "spotify:album:" + key ( i + 1 ), image };
            album.artists     = { { artists[ 0 ], primary } };
            album.releaseDate = QString::number ( 2026 - i / 2 );
            album.albumType   = i % 3 == 1 ? "single" : "album";
            album.trackCount  = i % 3 == 1 ? 2 : 10 + i;
            records.items << album;
            SpotifyItem song{
                albums[ i ],
                artists[ 0 ],
                albums[ 0 ],
                "spotify:track:" + key ( i + 1 ),
                image,
                154000 + i * 4620
            };
            song.artists  = album.artists;
            song.albumUri = album.uri;
            if ( i == 1 )
            {
                song.artist += ", " + artists[ 1 ];
                song.artists.append ( { artists[ 1 ], guest } );
            }
            music.items << song;
        }
        people.total       = 10;
        records.total      = 18;
        records.nextOffset = 10;
        music.total        = 10;
        auto loadArtwork   = [ & ]
        {
            for ( auto it = art.cbegin (); it != art.cend (); ++it )
                api->coverReady ( it.key (), it.value () );
            QCoreApplication::processEvents ();
        };
        auto deliver = [ & ] ( const SpotifyPage& page )
        {
            api->pageReady ( page );
            loadArtwork ();
            QEvent leave ( QEvent::Leave );
            QCoreApplication::sendEvent ( rows->viewport (), &leave );
        };
        auto browse = [ & ] ( const QString& name )
        {
            const QSignalBlocker offline ( api );
            click ( name );
        };
        click ( "nav1" );
        scope->setCurrentIndex ( 3 );
        QVERIFY ( scope->currentText ().contains ( "艺人" ) );
        field->setText ( "北" );
        browse ( "searchSubmit" );
        deliver ( people );
        QCOMPARE ( rows->count (), 10 );
        QCOMPARE ( rows->viewMode (), QListView::IconMode );
        QVERIFY ( !component ( "addToQueue" )->isVisible () );
        QVERIFY ( !component ( "showArtist" )->isVisible () );
        snapshot ( *main, "24-artist-search" );
        rows->setFocus ();
        QTest::keyClick ( rows, Qt::Key_Right );
        QCOMPARE ( rows->currentRow (), 1 );
        QTest::keyClick ( rows, Qt::Key_Left );
        {
            const QSignalBlocker offline ( api );
            QTest::keyClick ( rows, Qt::Key_Return );
        }
        QCOMPARE ( library->page (), Library::Page::Artist );
        deliver ( records );
        QVERIFY ( component ( "collectionLink" )->isVisible () );
        QCOMPARE ( title->text (), artists[ 0 ] );
        QVERIFY ( !component ( "playCollection" )->isVisible () );
        QVERIFY ( status->text ().contains ( "18" ) );
        api->artistReady ( people.items[ 1 ] );
        QCOMPARE ( title->text (), artists[ 0 ] );
        browse ( "saveAlbum" );
        api->albumStatesReady ( { { records.items[ 0 ].uri, false } } );
        QVERIFY ( main->findChild<QPushButton*> ( "saveAlbum" )->text ().contains ( "收藏专辑" ) );
        snapshot ( *main, "25-artist" );
        browse ( "nextPage" );
        deliver ( { records.items.sliced ( 2 ), -1, 18 } );
        QVERIFY ( status->text ().contains ( "第 2 页" ) );
        browse ( "previousPage" );
        deliver ( records );
        QVERIFY ( status->text ().contains ( "第 1 页" ) );
        browse ( "releaseGroup2" );
        deliver ( { { records.items[ 1 ], records.items[ 4 ], records.items[ 7 ] }, -1, 3 } );
        QVERIFY ( status->text ().contains ( "单曲" ) );
        rows->setCurrentRow ( 1 );
        browse ( "openResult" );
        QCOMPARE ( library->page (), Library::Page::Album );
        QCOMPARE ( title->text (), albums[ 4 ] );
        deliver ( music );
        QCOMPARE ( rows->viewMode (), QListView::ListMode );
        QVERIFY ( component ( "showArtist" )->isVisible () );
        QCOMPARE ( rows->currentRow (), 0 );
        click ( "back" );
        QCOMPARE ( library->page (), Library::Page::Artist );
        QCOMPARE ( rows->currentRow (), 1 );
        QCOMPARE ( rows->count (), 3 );
        QVERIFY ( main->findChild<QPushButton*> ( "releaseGroup2" )->isChecked () );
        click ( "back" );
        QCOMPARE ( library->page (), Library::Page::Search );
        QCOMPARE ( scope->currentIndex (), 3 );
        QCOMPARE ( field->text (), QString ( "北" ) );
        browse ( "savedAlbums" );
        deliver ( { records.items, -1, 10 } );
        QCOMPARE ( library->page (), Library::Page::SavedAlbums );
        QVERIFY ( component ( "showArtist" )->isVisible () );
        snapshot ( *main, "26-saved-albums" );
        const auto card = rows->visualItemRect ( rows->item ( 0 ) );
        QVERIFY ( card.width () > 100 && rows->viewport ()->rect ().contains ( card.center () ) );
        {
            const QSignalBlocker offline ( api );
            QTest::mouseClick (
                rows->viewport (),
                Qt::LeftButton,
                Qt::NoModifier,
                card.bottomLeft () + QPoint ( 25, -37 )
            );
        }
        QCOMPARE ( library->page (), Library::Page::Artist );
        api->artistReady ( people.items[ 0 ] );
        deliver ( records );
        main->resize ( 390, 570 );
        QCoreApplication::processEvents ();
        QCOMPARE ( rows->viewMode (), QListView::ListMode );
        QVERIFY ( rows->viewport ()->rect ().contains ( rows->visualItemRect ( rows->item ( 0 ) ) ) );
        QVERIFY ( rows->visualItemRect ( rows->item ( 1 ) ).right () < rows->viewport ()->width () );
        QVERIFY ( component ( "releaseGroup4" )->isVisible () );
        QVERIFY ( status->text ().contains ( "18 张唱片" ) );
        QVERIFY ( status->text ().contains ( "第 1 页" ) );
        QVERIFY ( status->toolTip ().contains ( "艺人" ) );
        snapshot ( *main, "27-artist-narrow" );
        browse ( "openResult" );
        deliver ( music );
        rows->setCurrentRow ( 1 );
        bool chosen = false;
        QTimer::singleShot (
            65,
            this,
            [ & ]
            {
                auto* menu = qobject_cast<QMenu*> ( QApplication::activePopupWidget () );
                if ( !menu )
                    return;
                const auto cleanup = qScopeGuard (
                    [ menu ]
                    {
                        menu->close ();
                    }
                );
                QCOMPARE ( menu->actions ().size (), 2 );
                menu->setActiveAction ( menu->actions ().at ( 1 ) );
                QTest::keyClick ( menu, Qt::Key_Return );
                chosen = true;
            }
        );
        browse ( "showArtist" );
        QVERIFY ( chosen );
        QCOMPARE ( title->text (), artists[ 1 ] );
        deliver ( { records.items.mid ( 0, 2 ), -1, 2 } );
        main->resize ( 1150, 754 );
        QCoreApplication::processEvents ();
        MediaTrack now;
        now.available = true;
        now.title     = albums[ 0 ];
        now.artist    = artists[ 0 ];
        now.artists   = { { artists[ 0 ], primary } };
        now.source    = "Spotify test";
        main->transport ().connection ().updated ( now );
        {
            const QSignalBlocker offline ( api );
            QTest::mouseClick ( main.get (), Qt::LeftButton, Qt::NoModifier, QPoint ( 108, main->height () - 34 ) );
        }
        QCOMPARE ( library->page (), Library::Page::Artist );
        QCOMPARE ( title->text (), artists[ 0 ] );
        deliver ( records );
        api->connectionChanged ( false );
        QCOMPARE ( rows->count (), 0 );
        QVERIFY ( !component ( "collectionLink" )->isVisible () );
        QVERIFY ( component ( "resultsAccount" )->isVisible () );
        api->artistReady ( people.items.first () );
        QVERIFY ( title->text () != artists[ 0 ] );
        click ( "back" );
        QCOMPARE ( library->page (), Library::Page::Home );
        QVERIFY ( !api->connected () && !main->transport ().connection ().isEnabled () );
    }
    void playlistFilterAndSavedAlbums ()
    {
        auto       original = std::move ( main );
        const auto restore  = qScopeGuard (
            [ & ]
            {
                main = std::move ( original );
            }
        );
        main = std::make_unique<Window> ( temporary.filePath ( "collection.ini" ) );
        main->resize ( 1150, 754 );
        main->show ();
        main->activateWindow ();
        QVERIFY ( QTest::qWaitForWindowActive ( main.get () ) );
        auto* api     = main->transport ().connection ().spotify ();
        auto* library = main->findChild<Library*> ();
        auto* rows    = main->findChild<QListWidget*> ( "libraryResults" );
        auto* status  = main->findChild<QLabel*> ( "libraryStatus" );
        QVERIFY ( api && library && rows && status );
        QVERIFY ( !api->connected () && !main->transport ().connection ().isEnabled () );
        QVERIFY ( !component ( "playlistSearch" ) && !component ( "saveCollection" ) );
        // Feed only synthetic pages. The client has no token and cannot issue requests.
        api->connectionChanged ( true );
        auto browse = [ & ] ( const QString& name )
        {
            const QSignalBlocker block ( api );
            click ( name );
        };
        const QString cover = "fixture:album", artist = "spotify:artist:" + QString ( 22, 'A' );
        const auto    image   = Playback::sampleCover ();
        auto          deliver = [ & ] ( const SpotifyPage& page )
        {
            api->pageReady ( page );
            api->coverReady ( cover, image );
            QCoreApplication::processEvents ();
            QEvent leave ( QEvent::Leave );
            QCoreApplication::sendEvent ( rows->viewport (), &leave );
        };
        const QStringList titles =
            { "潮汐来信", "蓝色公路", "玻璃渡船", "夜深之后", "微光", "灯塔以北", "第一次靠岸", "晴空" };
        SpotifyPage first, second, records;
        first.total = second.total = 56;
        first.nextOffset           = 50;
        for ( int i = 0; i < 56; ++i )
        {
            const auto  key = QString::number ( i + 1 ).rightJustified ( 22, '0' );
            SpotifyItem item{
                titles.at ( ( i / 4 + 2 * i ) % 8 ),
                i % 4 == 0 ? "Echo Studio" : "星图",
                "岛屿以北",
                "spotify:track:" + key,
                cover,
                148000 + 2100 * i
            };
            item.albumUri = "spotify:album:" + key;
            item.artists  = { { item.artist, artist } };
            item.position = i;
            if ( i < 8 )
                records.items.append ( { item.title, item.artist, {}, item.albumUri, cover } );
            if ( i < 50 )
                first.items.append ( item );
            else
                second.items.append ( item );
        }
        // A playlist may contain duplicate occurrences; keep the later position.
        second.items[ 2 ]          = first.items[ 0 ];
        second.items[ 2 ].position = 52;
        browse ( "nav2" );
        deliver ( { { SpotifyItem{
            "沿海公路 · 夜航歌单",
            "Astra Studio",
            {},
            "spotify:playlist:" + QString ( 22, 'P' ),
            cover
        } } } );
        auto* newPlaylist = component ( "playlistNew" );
        QVERIFY ( newPlaylist && newPlaylist->isVisible () );
        main->resize ( 390, 460 );
        QCoreApplication::processEvents ();
        QVERIFY ( !newPlaylist->geometry ().intersects ( component ( "refreshList" )->geometry () ) );
        snapshot ( *main, "28-playlists-new" );
        bool    form = false;
        QObject dialogs;
        auto    menuOffers = [ & ] ( const QString& action, const QString& shot )
        {
            bool    visible = false;
            QObject watch;
            QTimer::singleShot (
                50,
                &watch,
                [ & ]
                {
                    auto* menu = qobject_cast<QMenu*> ( QApplication::activePopupWidget () );
                    if ( !menu )
                        return;
                    const auto close = qScopeGuard (
                        [ menu ]
                        {
                            menu->close ();
                        }
                    );
                    auto* command = menu->findChild<QAction*> ( action );
                    if ( !command || !command->isEnabled () )
                        return;
                    menu->setActiveAction ( command );
                    snapshot ( *menu, shot );
                    visible = true;
                }
            );
            rows->customContextMenuRequested ( rows->visualItemRect ( rows->currentItem () ).center () );
            QVERIFY ( visible );
        };
        menuOffers ( "menuEditPlaylist", "34-playlist-edit-menu" );
        QTimer::singleShot (
            60,
            &dialogs,
            [ & ]
            {
                auto* panel = qobject_cast<QDialog*> ( QApplication::activeModalWidget () );
                if ( !panel )
                    return;
                auto* field  = panel->findChild<QLineEdit*> ( "playlistName" );
                auto* choice = panel->findChild<QPushButton*> ( "playlistPrivate" );
                form         = field && field->isVisible () && choice && choice->isChecked ();
                panel->reject ();
            }
        );
        click ( "playlistNew" );
        QVERIFY ( form );
        QCOMPARE ( library->page (), Library::Page::Playlists );
        main->resize ( 1150, 754 );
        browse ( "openResult" );
        auto* field   = main->findChild<QLineEdit*> ( "playlistSearch" );
        auto* matches = main->findChild<QLabel*> ( "playlistMatches" );
        QVERIFY ( field && matches && field->isVisible () );
        QVERIFY ( !component ( "refreshList" )->isEnabled () );
        deliver ( first );
        main->resize ( 390, 460 );
        QCoreApplication::processEvents ();
        auto* add = component ( "playlistAdd" );
        QVERIFY ( add && add->isVisible () && !newPlaylist->isVisible () );
        auto *move = component ( "playlistMove" ), *details = component ( "playlistEdit" );
        QVERIFY ( move && details && move->isVisible () && details->isVisible () );
        QVERIFY ( move->geometry ().left () > field->geometry ().right () );
        QVERIFY ( details->geometry ().left () > component ( "playCollection" )->geometry ().right () );
        QVERIFY ( details->geometry ().right () < component ( "refreshList" )->geometry ().left () );
        QVERIFY ( !add->geometry ().intersects ( component ( "addToQueue" )->geometry () ) );
        QVERIFY ( component ( "openResult" )->geometry ().right () < library->width () );
        QVERIFY ( component ( "previousPage" )->geometry ().left () >= 0 );
        snapshot ( *main, "28-playlist-add" );
        main->activateWindow ();
        QVERIFY ( QTest::qWaitForWindowActive ( main.get () ) );
        rows->setFocus ( Qt::TabFocusReason );
        QTRY_VERIFY ( rows->hasFocus () );
        QSignalSpy invoked ( qobject_cast<QPushButton*> ( add ), &QPushButton::clicked );
        bool       picker = false;
        QTimer::singleShot (
            60,
            &dialogs,
            [ & ]
            {
                auto* panel = qobject_cast<QDialog*> ( QApplication::activeModalWidget () );
                if ( !panel )
                    return;
                auto* feedback = panel->findChild<QLabel*> ( "playlistFeedback" );
                snapshot ( *panel, "28-playlist-offline" );
                picker = panel->findChild<QLineEdit*> ( "playlistFilter" ) && feedback
                      && feedback->text ().contains ( "Spotify" );
                panel->reject ();
            }
        );
        QTest::keyClick ( rows, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier );
        QCOMPARE ( invoked.count (), 1 );
        QVERIFY ( picker );
        // A synthetic connection signal does not issue credentials. The
        // management dialogs must stay read-only when the profile GET fails.
        auto keyboard = [ & ] ( Qt::Key key, Qt::KeyboardModifiers mods, const QString& title )
        {
            main->activateWindow ();
            QTRY_VERIFY ( main->isActiveWindow () );
            rows->setFocus ( Qt::TabFocusReason );
            QTRY_VERIFY ( rows->hasFocus () );
            bool    opened = false;
            QObject watch;
            QTimer::singleShot (
                60,
                &watch,
                [ & ]
                {
                    auto* panel = qobject_cast<QDialog*> ( QApplication::activeModalWidget () );
                    if ( !panel )
                        return;
                    auto* hint   = panel->findChild<QLabel*> ( "playlistFeedback" );
                    auto* button = panel->findChild<QPushButton*> ( "playlistSubmit" );
                    opened = panel->windowTitle () == title && hint && hint->text ().contains ( "Spotify" ) && button
                          && button->text () == "重新读取";
                    panel->reject ();
                }
            );
            QTest::keyClick ( rows, key, mods );
            QVERIFY ( opened );
            main->activateWindow ();
            QTRY_VERIFY ( main->isActiveWindow () );
            rows->setFocus ( Qt::TabFocusReason );
        };
        keyboard ( Qt::Key_F2, Qt::NoModifier, "编辑歌单" );
        keyboard ( Qt::Key_M, Qt::ControlModifier | Qt::ShiftModifier, "移动曲目" );
        keyboard ( Qt::Key_Delete, Qt::NoModifier, "从歌单移除" );
        QCOMPARE ( library->page (), Library::Page::Playlist );
        main->resize ( 1150, 754 );
        main->activateWindow ();
        QVERIFY ( QTest::qWaitForWindowActive ( main.get () ) );
        QCoreApplication::processEvents ();
        rows->setCurrentRow ( 19 );
        rows->scrollToItem ( rows->currentItem (), QAbstractItemView::PositionAtCenter );
        QCoreApplication::processEvents ();
        const auto before = rows->verticalScrollBar ()->value ();
        QVERIFY ( before > 0 );
        QTest::keyClick ( main.get (), Qt::Key_F, Qt::ControlModifier );
        QVERIFY ( field->hasFocus () );
        field->setText ( QStringLiteral ( "ｅＣＨＯ  岛屿" ) );
        QCOMPARE ( rows->count (), 13 );
        QVERIFY ( !component ( "nextPage" )->isVisible () );
        QTRY_VERIFY ( component ( "playlistRetry" )->isVisible () );
        QVERIFY ( status->text ().contains ( "Spotify" ) );
        QCOMPARE ( rows->count (), 13 );
        browse ( "playlistRetry" );
        deliver ( second );
        QCOMPARE ( rows->count (), 14 );
        QVERIFY ( matches->text ().contains ( "14" ) );
        QVERIFY ( status->text ().contains ( "56" ) );
        QCOMPARE ( rows->item ( 0 )->text (), rows->item ( 13 )->text () );
        QCOMPARE ( rows->item ( 0 )->data ( Qt::AccessibleDescriptionRole ).toString (), "歌单第 1 项" );
        QCOMPARE ( rows->item ( 13 )->data ( Qt::AccessibleDescriptionRole ).toString (), "歌单第 53 项" );
        field->setText ( "missing" );
        QCOMPARE ( rows->count (), 0 );
        QVERIFY ( !component ( "showAlbum" )->isVisible () );
        main->resize ( 390, 570 );
        QCoreApplication::processEvents ();
        snapshot ( *main, "28-playlist-empty" );
        field->setText ( "Echo" );
        QCOMPARE ( rows->count (), 14 );
        api->coverReady ( cover, image );
        QVERIFY ( component ( "openResult" )->geometry ().right () < library->width () );
        QVERIFY ( !component ( "showArtist" )->geometry ().intersects ( component ( "showAlbum" )->geometry () ) );
        snapshot ( *main, "29-playlist-narrow" );
        main->resize ( 1150, 754 );
        QCoreApplication::processEvents ();
        field->setText ( "echo 岛屿" );
        api->coverReady ( cover, image );
        field->setFocus ();
        QTest::keyClick ( field, Qt::Key_Return );
        QVERIFY ( rows->hasFocus () );
        rows->setCurrentRow ( 13 );
        rows->scrollToBottom ();
        const auto filtered    = rows->verticalScrollBar ()->value ();
        const auto filteredTop = rows->visualItemRect ( rows->currentItem () ).top ();
        snapshot ( *main, "30-playlist-filter" );
        keyboard ( Qt::Key_Up, Qt::AltModifier, "移动曲目" );
        keyboard ( Qt::Key_Delete, Qt::NoModifier, "从歌单移除" );
        QCOMPARE ( rows->currentRow (), 13 );
        browse ( "showAlbum" );
        QVERIFY ( !field->isVisible () );
        deliver ( { first.items.mid ( 0, 7 ), -1, 7 } );
        auto* save = main->findChild<QPushButton*> ( "saveCollection" );
        QVERIFY ( save && save->isVisible () && !save->isEnabled () );
        const auto uri = first.items[ 0 ].albumUri;
        api->albumStatesFailed ( { uri }, QStringLiteral ( "请重新连接" ) );
        QVERIFY ( save->isEnabled () && save->text ().contains ( "重试" ) );
        browse ( "saveCollection" );
        api->albumStatesReady ( { { uri, false } } );
        QVERIFY ( !save->isChecked () );
        // Failure keeps the old state. No acknowledgement is synthesized by the client.
        click ( "saveCollection" );
        QVERIFY ( !save->isChecked () && save->isEnabled () );
        browse ( "saveCollection" );
        QVERIFY ( !save->isEnabled () );
        api->albumStatesReady ( { { uri, false } } );
        api->albumSaveFinished ( uri, true, {} );
        QVERIFY ( save->isEnabled () && save->isChecked () );
        if ( auto* toast = component ( "timingNotice" ) )
            toast->hide ();
        snapshot ( *main, "31-album-saved" );
        main->resize ( 390, 570 );
        QCoreApplication::processEvents ();
        QVERIFY ( save->isVisible () && save->width () == 38 );
        QVERIFY ( !save->geometry ().intersects ( component ( "playCollection" )->geometry () ) );
        snapshot ( *main, "32-album-saved-narrow" );
        main->resize ( 1150, 754 );
        QCoreApplication::processEvents ();
        QTest::keyClick ( main.get (), Qt::Key_Left, Qt::AltModifier );
        QCOMPARE ( library->page (), Library::Page::Playlist );
        QCOMPARE ( field->text (), QString ( "echo 岛屿" ) );
        QCOMPARE ( rows->currentRow (), 13 );
        QCOMPARE ( rows->verticalScrollBar ()->value (), filtered );
        QCoreApplication::processEvents ();
        QCOMPARE ( rows->verticalScrollBar ()->value (), filtered );
        QCOMPARE ( rows->visualItemRect ( rows->currentItem () ).top (), filteredTop );
        menuOffers ( "menuMoveTrack", "35-playlist-move-menu" );
        menuOffers ( "menuRemoveTrack", "36-playlist-remove-menu" );
        bool offered = false;
        QTimer::singleShot (
            60,
            this,
            [ & ]
            {
                auto* menu = qobject_cast<QMenu*> ( QApplication::activePopupWidget () );
                if ( !menu )
                    return;
                const auto close = qScopeGuard (
                    [ menu ]
                    {
                        menu->close ();
                    }
                );
                auto* action = menu->findChild<QAction*> ( "menuSaveAlbum" );
                offered      = action && action->isEnabled () && action->text ().contains ( "移除" );
            }
        );
        rows->customContextMenuRequested ( rows->visualItemRect ( rows->currentItem () ).center () );
        QVERIFY ( offered );
        QTest::keyClick ( main.get (), Qt::Key_Escape );
        QVERIFY ( field->text ().isEmpty () );
        QCOMPARE ( rows->currentRow (), 19 );
        QCOMPARE ( rows->verticalScrollBar ()->value (), before );
        click ( "nextPage" );
        QCOMPARE ( rows->count (), 6 );
        field->setText ( "Echo" );
        QCOMPARE ( rows->count (), 14 );
        auto* clearFilter = field->findChild<QAbstractButton*> ( "clearSearch" );
        QVERIFY ( clearFilter && clearFilter->isVisible () );
        QTest::mouseClick ( clearFilter, Qt::LeftButton );
        QVERIFY ( field->hasFocus () && !clearFilter->isVisible () );
        QCOMPARE ( rows->count (), 6 );
        // An explicit refresh invalidates the cached pages. Closing a running
        // filter must also suppress late arrivals for that scan.
        browse ( "refreshList" );
        deliver ( second );
        {
            const QSignalBlocker block ( api );
            field->setText ( "echo" );
            processFor ( 310 );
            field->clear ();
        }
        deliver ( first );
        QCOMPARE ( rows->count (), 6 );
        QCOMPARE ( rows->item ( 0 )->text ().section ( '\n', 0, 0 ), second.items.at ( 0 ).title );
        browse ( "savedAlbums" );
        records.total = 8;
        deliver ( records );
        auto* selected = main->findChild<QPushButton*> ( "saveAlbum" );
        QVERIFY ( selected && selected->isChecked () && selected->isVisible () );
        rows->setCurrentRow ( 2 );
        bool used = false;
        QTimer::singleShot (
            75,
            this,
            [ & ]
            {
                auto* menu = qobject_cast<QMenu*> ( QApplication::activePopupWidget () );
                if ( !menu )
                    return;
                const auto close = qScopeGuard (
                    [ menu ]
                    {
                        menu->close ();
                    }
                );
                auto* action = menu->findChild<QAction*> ( "menuSaveAlbum" );
                QVERIFY ( action && action->isEnabled () && action->text ().contains ( "移除" ) );
                menu->setActiveAction ( action );
                snapshot ( *menu, "33-album-menu" );
                QTest::keyClick ( menu, Qt::Key_Return );
                used = true;
            }
        );
        {
            const QSignalBlocker block ( api );
            rows->customContextMenuRequested ( rows->visualItemRect ( rows->currentItem () ).center () );
        }
        QVERIFY ( used && !selected->isEnabled () );
        api->albumSaveFinished ( records.items[ 2 ].uri, false, {} );
        QCOMPARE ( rows->count (), 7 );
        QCOMPARE ( rows->currentRow (), 2 );
        QVERIFY ( rows->item ( 2 )->text ().contains ( records.items[ 3 ].title ) );
        browse ( "openResult" );
        deliver ( { first.items.mid ( 0, 6 ), -1, 6 } );
        QVERIFY ( save->isChecked () );
        browse ( "saveCollection" );
        api->albumSaveFinished ( records.items[ 3 ].uri, false, {} );
        click ( "back" );
        QCOMPARE ( rows->count (), 6 );
        QCOMPARE ( rows->currentRow (), 2 );
        QVERIFY ( rows->item ( 2 )->text ().contains ( records.items[ 4 ].title ) );
        browse ( "refreshList" );
        deliver ( { records.items, 50, 51 } );
        browse ( "nextPage" );
        deliver ( { { records.items.last () }, -1, 51 } );
        browse ( "openResult" );
        deliver ( { first.items.mid ( 0, 2 ), -1, 2 } );
        browse ( "saveCollection" );
        api->albumSaveFinished ( records.items.last ().uri, false, {} );
        browse ( "back" );
        deliver ( { records.items.mid ( 0, 7 ), -1, 50 } );
        QVERIFY ( !component ( "previousPage" )->isVisible () );
        QCOMPARE ( rows->count (), 7 );
        api->connectionChanged ( false );
        QVERIFY ( !selected->isVisible () && !field->isVisible () );
        QVERIFY ( !api->connected () && !main->transport ().connection ().isEnabled () );
    }
    void followAndSidebar ()
    {
        auto& play = main->transport ();
        QVERIFY ( !play.connection ().isEnabled () );
        write ( "海上工作室 - 灯岛.lrc", "[00:01.00]灯亮了\n[00:02.00]泛起微光" );
        write ( "海上工作室 - 灯岛.tr.lrc", "[00:01.00]A beacon\n[00:02.00]A glimmer" );
        MediaTrack t;
        t.available = true;
        t.title     = QStringLiteral ( "灯岛" );
        t.artist    = QStringLiteral ( "海上工作室" );
        t.source    = "Spotify test";
        t.duration  = 68000;
        t.position  = 1830;
        t.canSeek   = true;
        t.canToggle = true;
        play.connection ().updated ( t );
        QCOMPARE ( play.currentLine (), 0 );
        QCOMPARE ( play.position (), 1830 );
        QCOMPARE ( play.document ().lines.first ().translation, "A beacon" );
        QVERIFY ( component ( "library" )->isVisible () );
        QVERIFY ( component ( "homeLyrics" )->isAncestorOf ( component ( "lyricsCanvas" ) ) );
        QVERIFY ( !component ( "closePanel" )->isVisible () );
        click ( "nowPanel" );
        QVERIFY ( component ( "lyricsCanvas" )->isVisible () );
        QVERIFY ( !component ( "lyricsCanvas" )->geometry ().intersects ( component ( "library" )->geometry () ) );
        play.setOffset ( 220 );
        QCOMPARE ( play.currentLine (), 1 );
        t.playing = true;
        play.connection ().updated ( t );
        processFor ( 48 );
        QVERIFY ( play.position () > 1860 );
        t.position = 7110;
        t.playing  = false;
        t.title    = QStringLiteral ( "灯岛之二" );
        play.connection ().updated ( t );
        QCOMPARE ( play.offset (), 0 );
        QVERIFY ( play.document ().lines.isEmpty () );
        QCOMPARE ( play.position (), 7110 );
        QVERIFY ( component ( "emptyLookup" )->isVisible () );
        snapshot ( *main, "12-no-match" );
        play.openLyrics ( temporary.filePath ( "海上工作室 - 灯岛.lrc" ) );
        QVERIFY ( play.track ().available );
        t.title = QStringLiteral ( "灯岛" );
        play.connection ().updated ( t );
        QCOMPARE ( play.offset (), 220 );
        t.title = QStringLiteral ( "灯岛之二" );
        play.connection ().updated ( t );
        QVERIFY ( !play.document ().lines.isEmpty () );
        // Inject candidates synchronously before the delayed network request can start.
        auto* automatic = main->findChild<LyricsLookup*> ( "automaticLookup" );
        QVERIFY ( automatic );
        QSettings settings ( temporary.filePath ( "ui.ini" ), QSettings::IniFormat );
        settings.setValue ( "lyrics/online", true );
        t.title = QStringLiteral ( "海风吹过信箱" );
        play.connection ().updated ( t );
        settings.setValue ( "lyrics/online", false );
        const auto valid =
            LyricMatch{ t.title, t.artist, {}, "[00:01.20]信箱\n[00:01.20]Mailbox", "Test", t.duration, true };
        auto otherArtist = valid, otherDuration = valid;
        otherArtist.artist = "Other";
        otherArtist.text   = "[00:01.20]Artist mismatch";
        otherDuration.duration += 5000;
        otherDuration.text = "[00:01.20]Duration mismatch";
        automatic->finished ( { otherArtist, otherDuration, valid }, {} );
        QVERIFY ( !play.document ().lines.isEmpty () );
        QCOMPARE ( play.document ().lines.front ().translation, "Mailbox" );
        QCOMPARE ( play.lyricSource (), "Test" );
        if ( auto* notice = main->findChild<QLabel*> ( "timingNotice" ) )
            notice->hide ();
        click ( "closePanel" );
        QVERIFY ( !component ( "closePanel" )->isVisible () );
        QVERIFY ( component ( "homeLyrics" )->isAncestorOf ( component ( "lyricsCanvas" ) ) );
        QVERIFY ( component ( "lyricsCanvas" )->isVisible () );
        play.connection ().updated ( MediaTrack{} );
        QVERIFY ( play.document ().lines.isEmpty () );
        QVERIFY ( component ( "homeAction" )->isVisible () );
    }
    void firstUseAtMinimumSize ()
    {
        auto       original = std::move ( main );
        const auto restore  = qScopeGuard (
            [ & ]
            {
                main = std::move ( original );
            }
        );
        main = std::make_unique<Window> ( temporary.filePath ( "first-use.ini" ) );
        main->setAttribute ( Qt::WA_ShowWithoutActivating );
        main->resize ( 390, 460 );
        main->show ();
        QVERIFY ( QTest::qWaitForWindowExposed ( main.get () ) );
        auto& play = main->transport ();
        QVERIFY ( !play.connection ().isEnabled () );
        QVERIFY ( !play.playing () );
        const auto* connectButton = component ( "account" );
        QVERIFY ( connectButton->isVisible () );
        QVERIFY ( !connectButton->geometry ().intersects ( component ( "minimize" )->geometry () ) );
        auto* preview = qobject_cast<QPushButton*> ( component ( "homeAction" ) );
        QVERIFY ( preview && preview->text ().contains ( QStringLiteral ( "静音" ) ) );
        QVERIFY ( preview->visibleRegion ().contains ( preview->rect ().center () ) );
        snapshot ( *main, "01-home-minimum" );
        click ( "nav1" );
        QVERIFY ( !connectButton->geometry ().intersects ( component ( "back" )->geometry () ) );
        auto* field = main->findChild<QLineEdit*> ( "searchQuery" );
        QVERIFY ( field && field->isVisible () );
        field->setText ( QStringLiteral ( "测试词" ) );
        QTest::keyClick ( field, Qt::Key_Return );
        QCOMPARE ( main->focusWidget (), component ( "searchConnect" ) );
        snapshot ( *main, "01-connect-minimum" );
        click ( "searchInstead" );
        QCOMPARE ( field->text (), QStringLiteral ( "测试词" ) );
        QCOMPARE ( main->focusWidget (), field );
        QVERIFY ( field->placeholderText ().contains ( QStringLiteral ( "艺人" ) ) );
        snapshot ( *main, "01-lyrics-minimum" );
        click ( "nav3" );
        QCOMPARE ( main->focusWidget (), component ( "resultsAccount" ) );
        click ( "nav0" );
        click ( "homeCover" );
        QCOMPARE ( play.mode (), Playback::Mode::Sample );
        QVERIFY ( play.playing () );
        QVERIFY ( !play.connection ().isEnabled () );
        QTest::keyClick ( component ( "lyricsCanvas" ), Qt::Key_Space );
        QVERIFY ( !play.playing () );
    }
    void liveHome ()
    {
        const auto path = temporary.filePath ( "sheet.ini" );
        Window     win ( path );
        win.show ();
        win.activateWindow ();
        QVERIFY ( QTest::qWaitForWindowActive ( &win ) );
        auto* library = win.findChild<Library*> ();
        auto* canvas  = win.findChild<Canvas*> ();
        auto* host    = win.findChild<QWidget*> ( "homeLyrics" );
        auto& play    = win.transport ();
        auto  find    = [ & ] ( const char* name )
        {
            return win.findChild<QWidget*> ( name );
        };
        auto press = [ & ] ( const char* name )
        {
            auto* control = find ( name );
            QVERIFY ( control && control->isVisible () && control->isEnabled () );
            QTest::mouseClick ( control, Qt::LeftButton );
            QCoreApplication::processEvents ();
        };
        auto checkCommands = [ & ]
        {
            QList<QRect> targets;
            for (
                const auto* name :
                { "homeSearch",
                    "homeAccount",
                    "homeOpen",
                    "homeAction",
                    "homeCover",
                    "homeApple",
                    "homeDesktop",
                    "homeIsland",
                    "homeDock" }
            )
            {
                auto* b = find ( name );
                if ( host->isVisible () && b == find ( "homeCover" ) )
                {
                    QVERIFY ( !b->isVisible () );
                    continue;
                }
                QVERIFY2 ( b && b->isVisible () && b->isEnabled (), name );
                const QRect area ( b->mapTo ( library, QPoint () ), b->size () );
                QVERIFY2 ( library->rect ().contains ( area ), name );
                QVERIFY2 ( b->visibleRegion ().contains ( b->rect ().center () ), name );
                for ( const auto& target : targets )
                    QVERIFY2 ( !target.intersects ( area ), name );
                targets << area;
            }
        };
        QVERIFY ( library && canvas && host );
        for (
            const auto& size :
            { QSize ( 390, 460 ), QSize ( 540, 695 ), QSize ( 720, 490 ), QSize ( 920, 680 ), QSize ( 1150, 754 ) }
        )
        {
            win.resize ( size );
            QCoreApplication::processEvents ();
            checkCommands ();
            QVERIFY ( !canvas->isVisible () && !play.connection ().isEnabled () && !play.playing () );
            if ( size.width () == 540 || size.width () == 720 )
                snapshot ( win, "home-idle-" + QString::number ( size.width () ) );
        }
        press ( "homeSearch" );
        QCOMPARE ( library->page (), Library::Page::Search );
        QVERIFY ( find ( "searchSources" )->isVisible () );
        press ( "nav0" );
        press ( "homeAction" );
        QCOMPARE ( play.mode (), Playback::Mode::Sample );
        QVERIFY ( play.playing () );
        QTest::keyClick ( canvas, Qt::Key_Space );
        QVERIFY ( !play.playing () );
        QTest::keyClick ( &win, Qt::Key_3, Qt::ControlModifier );
        QVERIFY ( canvas->parentWidget () == host && canvas->isVisible () );
        QVERIFY ( canvas->hasFocus () );
        QVERIFY ( canvas->mapTo ( library, QPoint () ).x () >= 65 );
        QVERIFY ( !find ( "closePanel" )->isVisible () );
        checkCommands ();
        snapshot ( win, "home-live" );
        const auto next  = play.currentLine () + 1;
        const auto point = canvas->rectFor ( next ).center ().toPoint ();
        QVERIFY ( canvas->rect ().contains ( point ) );
        QTest::mouseClick ( canvas, Qt::LeftButton, Qt::NoModifier, point );
        QCOMPARE ( play.currentLine (), next );
        QTest::keyClick ( canvas, Qt::Key_PageDown );
        QVERIFY ( canvas->browsing () );
        press ( "returnToSong" );
        QVERIFY ( !canvas->browsing () );
        press ( "nowPanel" );
        QVERIFY ( canvas->isVisible () && canvas->parentWidget () == &win && !host->isVisible () );
        snapshot ( win, "home-sidebar" );
        press ( "closePanel" );
        QVERIFY ( canvas->parentWidget () == host && canvas->isVisible () );
        press ( "homeAction" );
        QVERIFY ( canvas->isVisible () && !library->isVisible () && canvas->parentWidget () == &win );
        win.showHome ();
        win.resize ( 390, 460 );
        QCoreApplication::processEvents ();
        checkCommands ();
        QVERIFY ( canvas->parentWidget () == host && canvas->isVisible () && canvas->height () >= 145 );
        snapshot ( win, "home-live-390" );
        press ( "homeApple" );
        QVERIFY ( !library->isVisible () );
        write (
            "home-test.lrc",
            "[ti:风经过街角]\n[ar:离线测试]\n[00:00.00]清晨的车站\n[00:01.20]有一班新车开来\n[00:05.00]我向窗外望去\n"
        );
        win.openFiles ( { temporary.filePath ( "home-test.lrc" ) } );
        QCOMPARE ( play.mode (), Playback::Mode::Preview );
        play.seek ( 1400 );
        win.showHome ();
        QVERIFY ( canvas->parentWidget () == host && canvas->isVisible () );
        QCOMPARE ( play.currentLine (), 1 );
        QVERIFY ( win.findChild<QLabel*> ( "homeTitle" )->text ().contains ( "街角" ) );
        QVERIFY ( !play.connection ().isEnabled () );
        snapshot ( win, "home-local-390" );
        bool located = false;
        QTimer::singleShot (
            40,
            &win,
            [ & ]
            {
                if ( auto* dialog = qobject_cast<QDialog*> ( QApplication::activeModalWidget () ) )
                {
                    auto* field = dialog->findChild<QLineEdit*> ();
                    auto* rows  = dialog->findChild<QListWidget*> ();
                    if ( field && rows )
                    {
                        field->setText ( QStringLiteral ( "车站" ) );
                        located = rows->count () == 1 && rows->currentRow () == 0;
                    }
                    dialog->accept ();
                }
            }
        );
        QTest::keyClick ( canvas, Qt::Key_F, Qt::ControlModifier );
        QVERIFY ( located && canvas->browsing () );
        press ( "returnToSong" );
        // A wrapped line keeps the same seek target while its visible words advance.
        auto  doc        = play.document ();
        auto& line       = doc.lines[ 1 ];
        line.text        = QStringLiteral ( "清晨的车窗外，风吹过了街道。" ).repeated ( 13 );
        const auto start = line.start, end = line.end;
        for ( const bool words : { false, true } )
        {
            if ( words )
                for ( int i = 0; i < line.text.size (); ++i )
                    line.words.append (
                        { i,
                            1,
                            start + ( end - start ) * i / line.text.size (),
                            start + ( end - start ) * ( i + 1 ) / line.text.size () }
                    );
            play.useDocument ( doc );
            play.seek ( start + 5 );
            QTRY_VERIFY ( canvas->rectFor ( 1 ).top () >= 0 );
            const auto first = canvas->rectFor ( 1 );
            QVERIFY ( first.height () > canvas->height () );
            play.seek ( end - 5 );
            QTRY_VERIFY ( canvas->rectFor ( 1 ).bottom () <= canvas->height () );
            QVERIFY ( first.top () - canvas->rectFor ( 1 ).top () > canvas->height () / 2. );
            QCOMPARE ( canvas->indexUnder ( canvas->rect ().center () ), 1 );
        }
        snapshot ( win, "home-wrap-390" );
    }
    void albumAndAnimation ()
    {
        click ( "homeAction" );
        auto& play = main->transport ();
        QCOMPARE ( play.mode (), Playback::Mode::Sample );
        QCOMPARE ( play.title (), QStringLiteral ( "潮汐来信" ) );
        QCOMPARE ( play.currentLine (), 5 );
        QVERIFY ( play.document ().hasWords () );
        QVERIFY ( play.document ().hasTranslation () );
        QVERIFY ( play.playing () );
        const auto start = play.position ();
        QTRY_VERIFY ( play.position () > start );
        click ( "play" );
        QVERIFY ( !play.playing () );
        QVERIFY ( !play.cover ().isNull () );
        auto* canvas = main->findChild<Canvas*> ();
        QVERIFY ( canvas && canvas->isVisible () );
        QVERIFY ( canvas->rectFor ( 5 ).center ().y () > 100. );
        snapshot ( *main, "02-immersive" );
        PaintTrace paint;
        canvas->installEventFilter ( &paint );
        play.seek ( 31100 );
        paint.start ();
        click ( "play" );
        QVERIFY ( play.playing () );
        const bool perf = qEnvironmentVariableIsSet ( "ASTRA_LYRICS_BENCHMARK" );
        processFor ( perf ? 7150 : 1440 );
        canvas->removeEventFilter ( &paint );
        click ( "play" );
        QVERIFY ( !play.playing () );
        QVERIFY ( play.currentLine () >= 6 );
        QVERIFY ( paint.stamps.size () >= 6 );
        QList<double> deltas;
        for ( int i = 1; i < paint.stamps.size (); ++i )
            deltas.append ( ( paint.stamps[ i ] - paint.stamps[ i - 1 ] ) / 1e6 );
        std::sort ( deltas.begin (), deltas.end () );
        stats[ "canvasPaintCount" ] = paint.stamps.size ();
        stats[ "sampleMs" ]         = ( paint.stamps.last () - paint.stamps.first () ) / 1e6;
        stats[ "paintGapP50Ms" ]    = deltas[ deltas.size () / 2 ];
        stats[ "paintGapP95Ms" ]    = deltas[ qFloor ( ( deltas.size () - 1 ) * .95 ) ];
        stats[ "paintGapMaxMs" ]    = deltas.last ();
        stats[ "paintGapP99Ms" ]    = deltas[ qFloor ( ( deltas.size () - 1 ) * .99 ) ];
        stats[ "gapsOver33ms" ]     = int ( std::count_if (
            deltas.cbegin (),
            deltas.cend (),
            [] ( double d )
            {
                return d > 33.0;
            }
        ) );
        stats[ "songPositionMs" ]   = play.position ();
        stats[ "lastActiveLine" ]   = play.currentLine ();
        const int target            = play.currentLine () + 1;
        processFor ( 690 );
        auto point = canvas->rectFor ( target ).center ().toPoint ();
        QCOMPARE ( canvas->indexUnder ( point ), target );
        QTest::mouseClick ( canvas, Qt::LeftButton, Qt::NoModifier, point );
        QCOMPARE ( play.currentLine (), target );
        click ( "translate" );
        QVERIFY ( !static_cast<QAbstractButton*> ( component ( "translate" ) )->isChecked () );
        click ( "translate" );
        QVERIFY ( static_cast<QAbstractButton*> ( component ( "translate" ) )->isChecked () );
        QTest::keyClick ( canvas, Qt::Key_BracketRight );
        QCOMPARE ( play.offset (), 100 );
        QTest::keyClick ( canvas, Qt::Key_BracketLeft );
        QCOMPARE ( play.offset (), 0 );
        component ( "seek" )->setFocus ();
        const int x = component ( "seek" )->width () / 2;
        QTest::mouseClick ( component ( "seek" ), Qt::LeftButton, Qt::NoModifier, QPoint ( x, 10 ) );
        QVERIFY ( qAbs ( play.position () - play.duration () / 2 ) < 500 );
    }
    void layoutsAndNavigation ()
    {
        if ( auto* notice = main->findChild<QLabel*> ( "timingNotice" ) )
            notice->hide ();
        main->transport ().seek ( 28500 );
        main->showSong ( false );
        QVERIFY ( component ( "spotifyLyrics" )->isVisible () );
        QVERIFY ( component ( "spotifyLyrics" )->geometry ().right () < component ( "queue" )->x () );
        snapshot ( *main, "03-spotify" );
        click ( "spotifyLyrics" );
        QVERIFY ( component ( "library" )->isVisible () );
        QVERIFY ( component ( "globalSearch" )->isVisible () );
        click ( "nowPanel" );
        QVERIFY ( component ( "lyricsCanvas" )->isVisible () );
        snapshot ( *main, "12-sidebar" );
        click ( "closePanel" );
        click ( "nav1" );
        QVERIFY ( component ( "searchQuery" )->isVisible () );
        auto* scope = main->findChild<QComboBox*> ( "searchScope" );
        scope->setCurrentIndex ( 1 );
        auto* priority = main->findChild<Sources*> ( "searchSources" );
        QVERIFY ( priority && priority->isVisible () );
        auto* first = priority->findChild<QComboBox*> ( "priority1" );
        first->setCurrentIndex ( 2 );
        QCOMPARE ( priority->order (), QStringList ( { "lrclib", "netease", "qq" } ) );
        first->setCurrentIndex ( 3 );
        QCOMPARE ( priority->order (), QStringList ( { "netease", "qq" } ) );
        first->setCurrentIndex ( 2 );
        snapshot ( *main, "04-search" );
        main->resize ( 397, 615 );
        QCoreApplication::processEvents ();
        snapshot ( *main, "04-search-small" );
        click ( "nav0" );
        snapshot ( *main, "01-home-narrow" );
        main->resize ( 1150, 754 );
        click ( "nav0" );
        click ( "appleLyrics" );
        QVERIFY ( !component ( "library" )->isVisible () );
        main->resize ( 442, 692 );
        QCoreApplication::processEvents ();
        QVERIFY ( component ( "lyricsCanvas" )->width () > 330 );
        QVERIFY ( component ( "play" )->geometry ().intersects ( main->rect () ) );
        snapshot ( *main, "05-portrait" );
        main->resize ( 390, 460 );
        QCoreApplication::processEvents ();
        QVERIFY ( component ( "lyricsCanvas" )->height () > 150 );
        snapshot ( *main, "06-small" );
        main->resize ( 1150, 754 );
        main->showSong ( true );
    }
    void homeAndMenu ()
    {
        main->showHome ();
        click ( "railToggle" );
        QVERIFY ( component ( "nav0" )->width () < 70 );
        click ( "railToggle" );
        QVERIFY ( component ( "nav0" )->width () > 100 );
        auto*              service = main->transport ().connection ().spotify ();
        QList<SpotifyItem> tracks, collections;
        for ( int i = 0; i < 9; ++i )
        {
            tracks << SpotifyItem{
                QStringLiteral ( "测试曲目 %1" ).arg ( i + 1 ),
                QStringLiteral ( "测试艺人" ),
                {},
                "spotify:track:test",
                {},
                1000
            };
            collections << SpotifyItem{
                QStringLiteral ( "测试歌单 %1" ).arg ( i + 1 ),
                QStringLiteral ( "测试账户" ),
                {},
                "spotify:playlist:test",
                {},
                0
            };
        }
        service->recentReady ( tracks );
        service->playlistsReady ( collections );
        QCoreApplication::processEvents ();
        QVERIFY ( component ( "recentItem0" )->isVisible () );
        QVERIFY ( component ( "playlistItem0" )->isVisible () );
        QVERIFY ( !component ( "recentItem0" )->geometry ().intersects ( component ( "playlistItem0" )->geometry () ) );
        auto* scroll = component ( "library" )->findChild<QScrollArea*> ();
        QVERIFY ( scroll );
        QTest::keyClick ( scroll->verticalScrollBar (), Qt::Key_End );
        QTRY_VERIFY ( !component ( "playlistItem0" )->visibleRegion ().isEmpty () );
        snapshot ( *main, "13-synthetic-shelves" );
        main->resize ( 1600, 900 );
        click ( "nowPanel" );
        QTest::keyClick ( scroll->verticalScrollBar (), Qt::Key_Home );
        QTRY_VERIFY ( !component ( "recentItem0" )->visibleRegion ().isEmpty () );
        QVERIFY ( component ( "lyricsCanvas" )->isVisible () );
        QVERIFY ( component ( "recentItem0" )->y () < component ( "homeCover" )->y () );
        snapshot ( *main, "player" );
        click ( "spotifyLyrics" );
        QVERIFY ( !component ( "library" )->isVisible () );
        click ( "spotifyLyrics" );
        click ( "closePanel" );
        main->resize ( 1150, 754 );
        service->recentReady ( {} );
        service->playlistsReady ( {} );
        QVERIFY ( !component ( "recentItem0" ) );
        bool opened = false;
        QTimer::singleShot (
            90,
            this,
            [ & ]
            {
                if ( auto* menu = qobject_cast<QMenu*> ( QApplication::activePopupWidget () ) )
                {
                    opened = menu->actions ().size () > 6 && menu->findChild<QAction*> ( "openSpotify" );
                    snapshot ( *menu, "14-menu" );
                    menu->close ();
                }
            }
        );
        click ( "menu" );
        QVERIFY ( opened );
        main->showSong ( true );
    }
    void manualMatch ()
    {
        main->showHome ();
        auto* input = main->findChild<QLineEdit*> ( "globalSearch" );
        QVERIFY ( input && input->isVisible () );
        QTest::keyClick ( main.get (), Qt::Key_K, Qt::ControlModifier );
        input->setText ( QStringLiteral ( "测试标题" ) );
        QTest::keyClick ( input, Qt::Key_Return );
        auto* field = main->findChild<QLineEdit*> ( "searchQuery" );
        QVERIFY ( field && field->isVisible () );
        QCOMPARE ( field->text (), input->text () );
        auto* lookup = main->findChild<LyricsLookup*> ( "manualLookup" );
        QVERIFY ( lookup );
        main->findChild<QComboBox*> ( "searchScope" )->setCurrentIndex ( 1 );
        lookup->finished (
            { LyricMatch{ "Title", "Artist", {}, "[00:00.000]小舟\n[00:00.000]Little boat", "Fixture", 3500, true } },
            {}
        );
        auto* rows = main->findChild<QListWidget*> ( "libraryResults" );
        QVERIFY ( rows && rows->currentRow () == 0 );
        QVERIFY ( rows->item ( 0 )->text ().contains ( "Fixture" ) );
        QTimer::singleShot (
            60,
            this,
            []
            {
                if ( auto* dialog = qobject_cast<QDialog*> ( QApplication::activeModalWidget () ) )
                    dialog->accept ();
            }
        );
        click ( "openResult" );
        QCOMPARE ( main->transport ().mode (), Playback::Mode::Preview );
        QCOMPARE ( main->transport ().title (), "Title" );
        QCOMPARE ( main->transport ().lyricSource (), "Fixture" );
        QCOMPARE ( main->transport ().document ().lines.first ().translation, "Little boat" );
        main->transport ().sample ();
        main->showSong ( true );
    }
#ifdef Q_OS_WIN
    void nativeWindowTransitions ()
    {
        if ( QGuiApplication::platformName () != "windows" )
            QSKIP ( "Requires a native Windows desktop" );
        main->showHome ();
        const auto hwnd = reinterpret_cast<HWND> ( main->winId () );
        main->setAttribute ( Qt::WA_ShowWithoutActivating, false );
        QVERIFY ( main->testAttribute ( Qt::WA_QuitOnClose ) );
        QVERIFY ( IsWindowVisible ( hwnd ) );
        QVERIFY ( GetWindow ( hwnd, GW_OWNER ) == nullptr );
        QVERIFY ( !( GetWindowLongPtr ( hwnd, GWL_EXSTYLE ) & WS_EX_TOOLWINDOW ) );
        QVERIFY ( !( GetWindowLongPtr ( hwnd, GWL_STYLE ) & WS_CHILD ) );
        QVERIFY ( !main->isModal () );
        const auto bounds = main->geometry ();
        RECT       rc{};
        QVERIFY ( GetWindowRect ( hwnd, &rc ) );
        QCOMPARE (
            SendMessageW ( hwnd, WM_NCHITTEST, 0, MAKELPARAM ( rc.left + 2, rc.top + 2 ) ),
            LRESULT ( HTTOPLEFT )
        );
        QCOMPARE (
            SendMessageW ( hwnd, WM_NCHITTEST, 0, MAKELPARAM ( rc.right - 2, rc.bottom - 2 ) ),
            LRESULT ( HTBOTTOMRIGHT )
        );
        click ( "maximize" );
        QTRY_VERIFY ( main->isMaximized () && IsZoomed ( hwnd ) );
        QCOMPARE ( main->geometry ().size (), main->screen ()->availableGeometry ().size () );
        click ( "maximize" );
        QCOMPARE ( main->geometry ().size (), bounds.size () );
        click ( "minimize" );
        QTRY_VERIFY ( IsIconic ( hwnd ) );
        main->showNormal ();
        QTRY_VERIFY ( !IsIconic ( hwnd ) && IsWindowVisible ( hwnd ) && !main->isMinimized () );
        QVERIFY ( QTest::qWaitForWindowExposed ( main.get () ) );
        click ( "maximize" );
        QTRY_VERIFY ( main->isMaximized () && IsZoomed ( hwnd ) );
        main->transport ().sample ();
        main->showSong ( true );
        click ( "fullscreen" );
        QTRY_VERIFY ( main->isFullScreen () );
        click ( "fullscreen" );
        QTRY_VERIFY ( !main->isFullScreen () && main->isMaximized () );
        click ( "maximize" );
        QTRY_VERIFY ( !main->isMaximized () && !IsZoomed ( hwnd ) );
        QCOMPARE ( main->geometry ().size (), bounds.size () );
        main->showHome ();
        main->activateWindow ();
        QTest::keyClick ( main.get (), Qt::Key_K, Qt::ControlModifier );
        QTRY_COMPARE ( main->focusWidget (), component ( "globalSearch" ) );
        main->showSong ( true );
    }
#endif
    void wrapAndHighlight ()
    {
        auto& play = main->transport ();
        play.sample ();
        main->showSong ( true );
        main->resize ( 1150, 754 );
        play.seek ( 29200 );
        processFor ( 690 );
        snapshot ( *main, "ly-active" );
        play.seek ( 32100 );
        processFor ( 145 );
        snapshot ( *main, "ly-scroll" );
        auto* canvas = main->findChild<Canvas*> ();
        QVERIFY ( canvas );
        const QString text = QStringLiteral ( "雨停以后，路灯照在青石街道上" );
        auto          doc  = play.document ();
        auto&         line = doc.lines[ 5 ];
        line.text          = text;
        line.translation   = "After rain, lamplight rests on the stone street";
        line.words.clear ();
        for ( int n = 0; n < text.size (); ++n )
            line.words.append ( { n, 1, line.start + n * 320, line.start + ( n + 1 ) * 320 } );
        const auto start = line.start;
        play.useDocument ( doc );
        play.seek ( start + 1550 );
        processFor ( 690 );
        const auto box = canvas->rectFor ( 5 );
        QVERIFY ( box.height () > 130 );
        QCOMPARE ( canvas->indexUnder ( box.center ().toPoint () ), 5 );
        snapshot ( *main, "ly-wrap-1" );
        play.seek ( start + 3150 );
        processFor ( 50 );
        snapshot ( *main, "ly-wrap-2" );
        main->resize ( 430, 710 );
        processFor ( 50 );
        snapshot ( *main, "ly-portrait" );
        QVERIFY ( canvas->rect ().contains ( canvas->rectFor ( 5 ).center ().toPoint () ) );
        main->resize ( 390, 460 );
        processFor ( 50 );
        snapshot ( *main, "ly-small" );
        // Exercise more than a half viewport of travel even at the smallest font.
        line.text = text.repeated ( 10 );
        line.translation.clear ();
        line.words.clear ();
        for ( int n = 0; n < line.text.size (); ++n )
            line.words.append ( { n, 1, start + n * 30, start + ( n + 1 ) * 30 } );
        play.useDocument ( doc );
        play.seek ( start + 90 );
        processFor ( 690 );
        const auto first = canvas->rectFor ( 5 );
        QVERIFY ( first.height () > canvas->height () );
        QVERIFY ( first.top () >= 0 );
        snapshot ( *main, "ly-tall-start" );
        play.seek ( start + 4100 );
        processFor ( 690 );
        const auto last = canvas->rectFor ( 5 );

        QVERIFY ( last.bottom () < canvas->height () );
        QVERIFY ( first.top () - last.top () > canvas->height () / 2. );
        QCOMPARE ( play.currentLine (), 5 );
        QCOMPARE ( canvas->indexUnder ( canvas->rect ().center () ), 5 );
        snapshot ( *main, "ly-tall-end" );
        main->resize ( 1150, 754 );
        play.sample ();
        main->showSong ( true );
    }
    void floatingLyrics ()
    {
        const QStringList windows = { "desktop", "island", "dock" };
        for ( int i = 0; i < 3; ++i )
        {
            main->toggleFloating ( i );
            Floating* f = nullptr;
            for ( auto* w : QApplication::topLevelWidgets () )
                if ( w->objectName () == windows[ i ] )
                    f = qobject_cast<Floating*> ( w );
            QVERIFY ( f );
            QVERIFY ( QTest::qWaitForWindowExposed ( f ) );
            QVERIFY ( f->windowFlags ().testFlag ( Qt::WindowStaysOnTopHint ) );
            f->setExpansion ( 0 );
            snapshot ( *f, "07-" + windows[ i ] );
            f->setExpansion ( 1. );
            snapshot ( *f, "08-" + windows[ i ] + "-open" );
            f->lock ( true );
            QVERIFY ( f->isLocked () );
            QVERIFY ( f->windowFlags ().testFlag ( Qt::WindowTransparentForInput ) );
            f->lock ( false );
            QVERIFY ( !f->isLocked () );
            main->toggleFloating ( i );
            QVERIFY ( !f->isVisible () );
        }
    }
    void floatingLongLines_data ()
    {
        QTest::addColumn<int> ( "kind" );
        QTest::newRow ( "desktop" ) << 0;
        QTest::newRow ( "island" ) << 1;
        QTest::newRow ( "dock" ) << 2;
    }
    void floatingLongLines ()
    {
        QFETCH ( int, kind );
        const QString name = QTest::currentDataTag ();
        const auto    path = temporary.filePath ( name + ".ini" );
        QSettings     settings ( path, QSettings::IniFormat );
        settings.setValue ( "float/" + name + "/width", 292 );
        settings.sync ();
        Window win ( path );
        win.show ();
        auto& play = win.transport ();
        play.sample ();
        const QString line = "起点在海岸尽头的石桥，沿着发光的足迹穿过小巷，最后一盏路灯写着终点";
        play.useDocument (
            Document::parse (
                "[00:00.00]天刚亮\n[00:00.00]First light\n[00:08.00]" + line
                + "\n[00:08.00]The long path home\n[00:18.00]抵达\n[00:24.00]再见"
            )
        );
        play.seek ( 300 );
        win.showSong ( false );
        win.toggleFloating ( kind );
        Floating* f = nullptr;
        for ( auto* w : QApplication::topLevelWidgets () )
            if ( w->isVisible () && w->objectName () == name )
                f = qobject_cast<Floating*> ( w );
        QVERIFY ( f );
        QVERIFY ( QTest::qWaitForWindowExposed ( f ) );
        f->setExpansion ( 0 );
        QCOMPARE ( f->width (), 292 );
        if ( kind == 0 )
        {
            PaintTrace trace;
            f->installEventFilter ( &trace );
            play.toggle ();
            processFor ( 130 );
            trace.start ();
            processFor ( 300 );
            stats[ "staticDesktopPaints300ms" ] = trace.stamps.size ();
            f->removeEventFilter ( &trace );
            QVERIFY ( play.position () > 500 );
            play.toggle ();
        }
        auto frame = [ & ] ( qint64 ms, const QString& stage )
        {
            play.seek ( ms );
            snapshot ( *f, name + "-" + stage );
            return f->grab ().toImage ();
        };
        const auto start  = frame ( 8100, "start" );
        const auto middle = frame ( 13000, "middle" );
        const auto end    = frame ( 17800, "end" );
        QCOMPARE ( f->accessibleDescription (), line );
        QVERIFY ( start != middle && middle != end && start != end );
        play.seek ( 13000 );
        QCOMPARE ( f->grab ().toImage (), middle );
        if ( kind == 0 )
            QVERIFY ( stats[ "staticDesktopPaints300ms" ].toInt () <= 2 );
        play.sample ();
        const auto firstWord = frame ( 26500, "words-start" );
        const auto halfWord  = frame ( 28900, "words-middle" );
        const auto lastWord  = frame ( 31420, "words-end" );
        // Exclude the translation and cover, which can change independently of the word highlight.
        const auto highlight = [ kind ] ( const QImage& image )
        {
            const auto scale  = image.devicePixelRatio ();
            const int  left   = qRound ( ( kind == 0 ? 12 : 54 ) * scale );
            const int  right  = image.width () - qRound ( ( kind == 0 ? 12 : 46 ) * scale );
            const int  top    = kind == 0 ? qRound ( 36 * scale ) : 0;
            const int  bottom = kind == 0 ? qRound ( 84 * scale ) : image.height ();
            int        count  = 0;
            for ( int y = top; y < bottom; ++y )
                for ( int x = left; x < right; ++x )
                {
                    const auto c = image.pixelColor ( x, y );
                    if ( kind == 0 ? c.green () - c.red () > 50 && c.alpha () > 150 : c.red () > 185 )
                        ++count;
                }
            return count;
        };
        const auto half = highlight ( halfWord );
        QVERIFY ( highlight ( firstWord ) < half && half < highlight ( lastWord ) );
        if ( kind == 0 )
        {
            const auto subtitle = QRect (
                0,
                qRound ( 86 * firstWord.devicePixelRatio () ),
                firstWord.width (),
                qRound ( 29 * firstWord.devicePixelRatio () )
            );
            QVERIFY ( firstWord.copy ( subtitle ) != lastWord.copy ( subtitle ) );
        }
        f->close ();
        play.useDocument ( Document::parse ( "[00:00.000]第一行\n[00:03.000]新的一行" ) );
        play.seek ( 3500 );
        win.toggleFloating ( kind );
        QCOMPARE ( f->accessibleDescription (), "新的一行" );
    }
    void calibrateLyrics ()
    {
        const auto settingsPath = temporary.filePath ( "sync.ini" );
        Window     win ( settingsPath );
        win.resize ( 390, 460 );
        win.show ();
        QVERIFY ( QTest::qWaitForWindowExposed ( &win ) );
        auto& play = win.transport ();
        QVERIFY ( !play.connection ().isEnabled () );
        write (
            "听潮.lrc",
            "[ti:灯塔与潮声]\n[offset:250]\n[00:00.00]风从海上来\n[00:04.00]\n[00:07.00]灯火落进水里\n[00:12.00]"
            "今夜不靠岸\n[00:17.35]海岸线渐渐消失在晨曦中\n[01:31.000]天亮以后"
        );
        const auto file = temporary.filePath ( "听潮.lrc" );
        play.openLyrics ( file, true );
        play.seek ( 8200 );
        play.setOffset ( 100 );
        win.showSong ( false );
        auto* canvas = win.findChild<Canvas*> ();
        QVERIFY ( canvas );
        const auto key = "songs/" + QString::fromLatin1 ( QUrl::toPercentEncoding ( play.identity () ) ) + "/offset";
        QSettings  stored ( settingsPath, QSettings::IniFormat );
        QCOMPARE ( stored.value ( key ).toInt (), 100 );
        auto invoke = [ & ] ( auto action, bool menu = false )
        {
            win.activateWindow ();
            QVERIFY ( QTest::qWaitForWindowActive ( &win ) );
            bool    done = false;
            QObject guard;
            auto    test = [ & ]
            {
                auto* dialog = qobject_cast<QDialog*> ( QApplication::activeModalWidget () );
                QVERIFY ( dialog );
                const auto close = qScopeGuard (
                    [ & ]
                    {
                        if ( dialog->isVisible () )
                            dialog->reject ();
                    }
                );
                QCOMPARE ( dialog->objectName (), "timingDialog" );
                dialog->activateWindow ();
                QVERIFY ( QTest::qWaitForWindowActive ( dialog ) );
                auto* cues = dialog->findChild<QListView*> ( "syncCues" );
                auto* box  = dialog->findChild<QSpinBox*> ( "trackOffset" );
                QVERIFY ( cues && box );
                QVERIFY ( dialog->width () <= win.width () );
                action ( dialog, cues, box );
                done = true;
            };
            if ( menu )
            {
                const auto line = canvas->rectFor ( 3 ).center ().toPoint ();
                QCOMPARE ( canvas->indexUnder ( line ), 3 );
                QTimer::singleShot (
                    50,
                    &guard,
                    [ & ]
                    {
                        auto* popup = qobject_cast<QMenu*> ( QApplication::activePopupWidget () );
                        QVERIFY ( popup );
                        for ( auto* item : popup->actions () )
                            if ( item->text ().contains ( "按这句校准" ) )
                            {
                                popup->setActiveAction ( item );
                                QTimer::singleShot ( 50, &guard, test );
                                QTest::keyClick ( popup, Qt::Key_Return );
                                return;
                            }
                        popup->close ();
                        QFAIL ( "Missing calibration command" );
                    }
                );
                QTest::mouseClick ( canvas, Qt::RightButton, Qt::NoModifier, line );
            }
            else
            {
                QTimer::singleShot ( 50, &guard, test );
                QTest::keyClick ( &win, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier );
            }
            QVERIFY ( done );
        };
        invoke (
            [ & ] ( QDialog* dialog, QListView* list, QSpinBox* box )
            {
                QCOMPARE ( list->model ()->rowCount (), 5 );
                QCOMPARE ( list->currentIndex ().data ().toString (), "灯火落进水里" );
                snapshot ( *dialog, "timing-pick" );
                QTest::keyClick ( list, Qt::Key_Down );
                QCOMPARE ( list->currentIndex ().data ().toString (), "今夜不靠岸" );
                QKeyEvent held ( QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier, " ", true );
                QApplication::sendEvent ( list, &held );
                QCOMPARE ( box->value (), 100 );
                QElapsedTimer watch;
                watch.start ();
                QTest::keyClick ( list, Qt::Key_Space );
                stats[ "alignmentKeyMs" ] = watch.nsecsElapsed () / 1.e6;
                QCOMPARE ( box->value (), 3550 );
                QCOMPARE ( play.offset (), 3550 );
                QCOMPARE ( play.currentLine (), 3 );
                QCOMPARE ( play.position (), 8200 );
                QVERIFY ( !play.playing () );
                QCOMPARE ( stored.value ( key ).toInt (), 100 );
                snapshot ( *dialog, "timing-aligned" );
                QTest::keyClick ( list, Qt::Key_End );
                QTest::keyClick ( list, Qt::Key_Space );
                QCOMPARE ( play.offset (), 3550 );
                QVERIFY ( dialog->findChild<QLabel*> ( "guide" )->text ().contains ( "60" ) );
                QTest::keyClick ( dialog, Qt::Key_Escape );
            }
        );
        QCOMPARE ( play.offset (), 100 );
        processFor ( 700 );
        invoke (
            [ & ] ( QDialog* dialog, QListView* list, QSpinBox* box )
            {
                QCOMPARE ( list->currentIndex ().data ().toString (), "今夜不靠岸" );
                QTest::mouseClick ( dialog->findChild<QPushButton*> ( "syncCue" ), Qt::LeftButton );
                QCOMPARE ( box->value (), 3550 );
                QTest::mouseClick ( dialog->findChild<QPushButton*> ( "later" ), Qt::LeftButton );
                QCOMPARE ( play.offset (), 3450 );
                QTest::mouseClick ( dialog->findChild<QPushButton*> ( "applyTiming" ), Qt::LeftButton );
            },
            true
        );
        QCOMPARE ( stored.value ( key ).toInt (), 3450 );
        play.openLyrics ( file, true );
        QCOMPARE ( play.offset (), 3450 );
        play.seek ( 7800 );
        play.toggle ();
        win.resize ( 880, 590 );
        invoke (
            [ & ] ( QDialog* dialog, QListView* list, QSpinBox* )
            {
                QTest::keyClick ( list, Qt::Key_Home );
                QTest::keyClick ( list, Qt::Key_Down );
                const auto before = play.position ();
                QTest::keyClick ( list, Qt::Key_Space );
                const auto after = play.position ();
                QVERIFY ( play.playing () );
                QVERIFY ( play.offset () <= 6750 - before && play.offset () >= 6750 - after );
                snapshot ( *dialog, "timing-playing" );
                play.sample ();
                QVERIFY ( !dialog->isVisible () );
            }
        );
        QCOMPARE ( play.offset (), 0 );
        QCOMPARE ( stored.value ( key ).toInt (), 3450 );
        play.useDocument ( Document::parse ( "一行文字\n另一行" ) );
        invoke (
            [ & ] ( QDialog* dialog, QListView* list, QSpinBox* )
            {
                QVERIFY ( !list->isVisible () );
                QVERIFY ( !dialog->findChild<QPushButton*> ( "syncCue" )->isVisible () );
                dialog->reject ();
            }
        );
    }
    void editorSilentTiming ()
    {
        auto& play = main->transport ();
        write ( "无声计时.txt", "纸灯\n风停" );
        play.openLyrics ( temporary.filePath ( "无声计时.txt" ), true );
        main->showSong ( true );
        bool done = false;
        QTimer::singleShot (
            70,
            this,
            [ & ]
            {
                auto* dialog = qobject_cast<QDialog*> ( QApplication::activeModalWidget () );
                QVERIFY ( dialog );
                const auto close = qScopeGuard (
                    [ & ]
                    {
                        dialog->reject ();
                    }
                );
                auto* edit  = dialog->findChild<QPlainTextEdit*> ( "lyricsSource" );
                auto* apply = dialog->findChild<QPushButton*> ( "editorApply" );
                QVERIFY ( edit && apply );
                // An active modal widget can precede X11 activation. Shortcuts
                // are dispatched only after the dialog actually owns focus.
                dialog->activateWindow ();
                QVERIFY ( QTest::qWaitForWindowActive ( dialog ) );
                edit->setFocus ();
                QTRY_VERIFY ( edit->hasFocus () );
                QTest::keyClick ( edit, Qt::Key_Return, Qt::ControlModifier );
                QTest::keyClick ( edit, Qt::Key_Return, Qt::ControlModifier );
                QCOMPARE ( edit->toPlainText (), QString ( "[00:00.000]纸灯\n风停" ) );
                QTest::keyClick ( edit, Qt::Key_F6 );
                QTest::qWait ( 250 );
                QTRY_VERIFY ( !apply->isEnabled () );
                QTest::keyClick ( edit, Qt::Key_F6 );
                QTest::keyClick ( edit, Qt::Key_Return, Qt::ControlModifier );
                QTRY_VERIFY ( apply->isEnabled () );
                const auto sample = Document::parse ( edit->toPlainText () );
                QCOMPARE ( sample.lines.size (), 2 );
                QVERIFY ( sample.lines.last ().start >= 200 );
                QVERIFY ( !play.playing () );
                done = true;
            }
        );
        click ( "edit" );
        QVERIFY ( done );
        QVERIFY ( !play.document ().timed );
    }
    void editorTiming ()
    {
        auto& play = main->transport ();
        write ( "纸灯实验.lrc", "[00:00.000]纸灯实验\n[00:20.000]终点" );
        play.openLyrics ( temporary.filePath ( "纸灯实验.lrc" ), true );
        play.setOffset ( 100 );
        main->showSong ( true );
        bool done = false;
        QTimer::singleShot (
            70,
            this,
            [ & ]
            {
                auto* dialog = qobject_cast<QDialog*> ( QApplication::activeModalWidget () );
                QVERIFY ( dialog );
                const auto close = qScopeGuard (
                    [ & ]
                    {
                        if ( dialog->isVisible () )
                            dialog->reject ();
                    }
                );
                auto* edit  = dialog->findChild<QPlainTextEdit*> ( "lyricsSource" );
                auto* undo  = dialog->findChild<QPushButton*> ( "editorUndo" );
                auto* apply = dialog->findChild<QPushButton*> ( "editorApply" );
                QVERIFY ( edit && undo && apply );
                edit->setPlainText ( "[ti:纸灯实验]\n[offset:200]\n\n纸灯\n\n风停" );
                edit->setFocus ();
                QTest::qWait ( 250 );
                play.seek ( 700 );
                QTest::keyClick ( edit, Qt::Key_Return, Qt::ControlModifier );
                QCOMPARE ( edit->toPlainText (), QString ( "[ti:纸灯实验]\n[offset:200]\n\n[00:01.000]纸灯\n\n风停" ) );
                QCOMPARE ( edit->textCursor ().blockNumber (), 5 );
                QTest::keyClick ( edit, Qt::Key_Z, Qt::ControlModifier );
                QVERIFY ( !edit->toPlainText ().contains ( "[00:" ) );
                auto cursor = edit->textCursor ();
                cursor.movePosition ( QTextCursor::Start );
                cursor.movePosition ( QTextCursor::NextBlock, QTextCursor::MoveAnchor, 3 );
                edit->setTextCursor ( cursor );
                auto point = [ & ] ( int ms )
                {
                    play.seek ( ms );
                    QTest::keyClick ( edit, Qt::Key_F8 );
                };
                point ( 700 );
                const auto first = edit->toPlainText ();
                QVERIFY ( first.contains ( "[00:01.000]<00:01.000>纸灯" ) );
                point ( 600 );
                QCOMPARE ( edit->toPlainText (), first );
                point ( 1000 );
                QVERIFY ( edit->toPlainText ().contains ( "纸<00:01.300>灯" ) );
                QTest::mouseClick ( undo, Qt::LeftButton );
                QCOMPARE ( edit->toPlainText (), first );
                point ( 1100 );
                point ( 1700 );
                QVERIFY ( edit->toPlainText ().contains ( "纸<00:01.400>灯<00:02.000>" ) );
                QCOMPARE ( edit->textCursor ().blockNumber (), 5 );
                edit->setPlainText (
                    "[offset:200]\n[00:01.000]<00:01.000>纸<00:01.400>灯<00:02.000>\n"
                    "[00:01.00]纸做的灯\n[00:01.000]纸 灯\n\n[00:08.000]风停"
                );
                play.seek ( 2700 );
                QTest::keyClick ( edit, Qt::Key_Return, Qt::ControlModifier );
                QCOMPARE ( edit->textCursor ().blockNumber (), 5 );
                QVERIFY ( edit->toPlainText ().contains (
                    "[00:03.000]<00:03.000>纸<00:03.400>灯<00:04.000>\n"
                    "[00:03.000]纸做的灯\n[00:03.000]纸 灯"
                ) );
                play.seek ( 0 );
                QTest::keyClick ( edit, Qt::Key_F7 );
                QVERIFY ( play.playing () );
                play.toggle ();
                QVERIFY ( qAbs ( play.position () - 7700 ) < 150 );
                QTest::qWait ( 240 );
                auto* list = dialog->findChild<QListWidget*> ( "editorPreview" );
                QVERIFY ( list && list->count () == 2 );
                QVERIFY ( list->item ( 0 )->text ().contains ( "纸做的灯\n纸 灯" ) );
                snapshot ( *dialog, "editor-timing" );
                QTest::mouseClick ( apply, Qt::LeftButton );
                done = true;
            }
        );
        click ( "edit" );
        QVERIFY ( done );
        const auto roundTrip = Document::parse ( play.document ().serialize ( Format::EnhancedLrc ) );
        QCOMPARE ( roundTrip.lines.size (), 2 );
        const auto& row = roundTrip.lines.first ();
        QCOMPARE ( row.start, 2800 );
        QCOMPARE ( row.words.size (), 2 );
        QCOMPARE ( row.words.last ().start, 3200 );
        QCOMPARE ( row.words.last ().end, 3800 );
        QCOMPARE ( row.translation, QString ( "纸做的灯" ) );
        QCOMPARE ( row.phonetic, QString ( "纸 灯" ) );
    }
    void editorAndSettings ()
    {
        main->showSong ( true );
        bool interacted = false;
        QTimer::singleShot (
            70,
            this,
            [ & ]
            {
                auto* dialog = qobject_cast<QDialog*> ( QApplication::activeModalWidget () );
                if ( !dialog )
                    return;
                auto* editor = dialog->findChild<QPlainTextEdit*> ( "lyricsSource" );
                auto* apply  = dialog->findChild<QPushButton*> ( "editorApply" );
                auto* duet   = dialog->findChild<QPushButton*> ( "editorDuet" );
                if ( !editor || !apply || !duet )
                {
                    dialog->reject ();
                    return;
                }
                snapshot ( *dialog, "09-editor" );
                editor->setPlainText ( "[00:00.100]潮汐\n[00:02.000]远灯" );
                QTest::mouseClick ( duet, Qt::LeftButton );
                interacted = editor->toPlainText ().contains ( "(100," );
                QTest::mouseClick ( apply, Qt::LeftButton );
                if ( dialog->isVisible () )
                    dialog->reject ();
            }
        );
        click ( "edit" );
        QVERIFY ( interacted );
        QCOMPARE ( main->transport ().document ().lines.size (), 2 );
        bool accepted = false;
        QTimer::singleShot (
            80,
            this,
            [ & ]
            {
                auto* dialog = qobject_cast<QDialog*> ( QApplication::activeModalWidget () );
                if ( !dialog )
                    return;
                auto* size  = dialog->findChild<QSpinBox*> ( "lyricSize" );
                auto* theme = dialog->findChild<QComboBox*> ( "theme" );
                if ( size && theme )
                {
                    size->setValue ( 40 );
                    theme->setCurrentIndex ( 1 );
                    snapshot ( *dialog, "10-appearance" );
                    auto* tabs       = dialog->findChild<QTabWidget*> ( "settingsTabs" );
                    auto* autoLookup = dialog->findChild<QCheckBox*> ( "onlineLookup" );
                    auto* providers  = dialog->findChild<Sources*> ( "autoSources" );
                    if ( !tabs || !autoLookup || !providers || autoLookup->isChecked () )
                    {
                        dialog->reject ();
                        return;
                    }
                    tabs->setCurrentIndex ( 2 );
                    autoLookup->setChecked ( true );
                    providers->findChild<QComboBox*> ( "priority1" )->setCurrentIndex ( 1 );
                    snapshot ( *dialog, "10-sources" );
                    autoLookup->setChecked ( false );
                    accepted = true;
                    dialog->accept ();
                }
                else
                    dialog->reject ();
            }
        );
        click ( "appearance" );
        QVERIFY ( accepted );
        QSettings settings ( temporary.filePath ( "ui.ini" ), QSettings::IniFormat );
        QCOMPARE ( settings.value ( "appearance/size" ).toInt (), 40 );
        QCOMPARE ( settings.value ( "appearance/theme" ).toInt (), 1 );
        QCOMPARE ( Sources::read ( settings, true ), QStringList ( { "netease", "qq", "lrclib" } ) );
        QVERIFY ( !settings.value ( "lyrics/online" ).toBool () );
    }
    void localImport ()
    {
        write ( "海岸.lrc", "[ti:海岸]\n[00:01.00]海岸\n[00:02.00]静默" );
        write ( "海岸.tr.lrc", "[00:01.050]Shore\n[00:02.030]Silence" );
        write ( "海岸.roma.lrc", "[00:01.00]hai an\n[00:02.03]jing mo" );
        QMimeData payload;
        payload.setUrls ( { QUrl::fromLocalFile ( temporary.filePath ( "海岸.lrc" ) ) } );
        const auto      position = main->rect ().center ();
        QDragEnterEvent entry ( position, Qt::CopyAction, &payload, Qt::LeftButton, Qt::NoModifier );
        QApplication::sendEvent ( main.get (), &entry );
        QVERIFY ( entry.isAccepted () );
        QDropEvent drop ( position, Qt::CopyAction, &payload, Qt::LeftButton, Qt::NoModifier );
        QApplication::sendEvent ( main.get (), &drop );
        QVERIFY ( drop.isAccepted () );
        auto& play = main->transport ();
        QCOMPARE ( play.mode (), Playback::Mode::Preview );
        QCOMPARE ( play.document ().lines[ 0 ].translation, "Shore" );
        QCOMPARE ( play.document ().lines[ 1 ].phonetic, "jing mo" );
        play.seek ( 1824 );
        QCOMPARE ( play.currentLine (), 0 );
        play.step ( 1 );
        QCOMPARE ( play.position (), 2000 );
        play.setOffset ( 200 );
        play.openLyrics ( temporary.filePath ( "海岸.lrc" ) );
        QCOMPARE ( play.offset (), 200 );
        write ( "plain.txt", "潮汐来信\n第二段" );
        main->openFiles ( { temporary.filePath ( "plain.txt" ) } );
        QVERIFY ( !play.document ().timed );
        QVERIFY ( !play.canSeek () );
        QVERIFY ( !play.canPlay () );
        QVERIFY ( !play.connection ().isEnabled () );
        main->transport ().sample ();
        main->transport ().seek ( 30000 );
        main->showSong ( true );
        bool ok = false;
        QTimer::singleShot (
            80,
            this,
            [ & ]
            {
                auto* dialog = qobject_cast<QDialog*> ( QApplication::activeModalWidget () );
                if ( !dialog )
                    return;
                auto* rows = dialog->findChild<QListWidget*> ( "shareRows" );
                if ( rows && rows->count () > 4 )
                {
                    rows->item ( 4 )->setSelected ( true );
                    snapshot ( *dialog, "11-share" );
                    ok = true;
                }
                dialog->reject ();
            }
        );
        click ( "share" );
        QVERIFY ( ok );
    }
    void connectionDialog ()
    {
        main->showHome ();
        QSignalSpy notices ( &main->transport (), &Playback::notice );
        bool       opened = false;
        QTimer::singleShot (
            80,
            this,
            [ & ]
            {
                auto* dialog = qobject_cast<QDialog*> ( QApplication::activeModalWidget () );
                if ( !dialog )
                    return;
                const auto close = qScopeGuard (
                    [ dialog ]
                    {
                        dialog->reject ();
                    }
                );
                auto* login   = dialog->findChild<QPushButton*> ( "login" );
                auto* id      = dialog->findChild<QLineEdit*> ( "spotifyClientId" );
                auto* uri     = dialog->findChild<QLineEdit*> ( "spotifyCallback" );
                auto* copy    = dialog->findChild<QPushButton*> ( "spotifyCopy" );
                auto* problem = dialog->findChild<QLabel*> ( "spotifyIdProblem" );
                QVERIFY ( login && login->isVisible () && id && uri && copy && problem );
                QCOMPARE ( dialog->focusWidget (), id );
                QVERIFY ( uri->isReadOnly () );
                QCOMPARE ( uri->text (), QStringLiteral ( "http://127.0.0.1:43821/callback" ) );
                snapshot ( *dialog, "15-spotify-connect" );
                // Only use the in-process clipboard of the offscreen platform.
                if ( QGuiApplication::platformName () == "offscreen" )
                {
                    copy->click ();
                    QCOMPARE ( QApplication::clipboard ()->text (), uri->text () );
                }
                id->setText ( "bad-id" );
                QTest::keyClick ( id, Qt::Key_Return );
                QVERIFY ( problem->isVisible () );
                QCOMPARE ( notices.count (), 0 );
                QCOMPARE ( dialog->focusWidget (), id );
                QCOMPARE ( id->selectedText (), QStringLiteral ( "bad-id" ) );
                QTest::keyClick ( id, Qt::Key_A );
                QVERIFY ( !problem->isVisible () );
                opened = true;
            }
        );
        click ( "account" );
        QVERIFY ( opened );
        QVERIFY ( !main->transport ().connection ().spotify ()->connected () );
    }
    void cleanupTestCase ()
    {
        if ( main )
        {
            main->close ();
            main.reset ();
        }
        const auto data = QJsonDocument ( stats ).toJson ();
        if ( !captures.isEmpty () )
        {
            QFile out ( QDir ( captures ).filePath ( "timing.json" ) );
            QVERIFY ( out.open ( QIODevice::WriteOnly ) );
            QCOMPARE ( out.write ( data ), data.size () );
        }
        qInfo ().noquote () << data;
    }
};
QTEST_MAIN ( LyricInteractionTest )
#include "interaction_test.moc"
