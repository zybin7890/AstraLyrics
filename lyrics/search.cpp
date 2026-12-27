#include "library.h"
#include "searchview.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QVBoxLayout>

namespace Lyrics
{
namespace
{
constexpr int order[] = { AllMusic, Songs, Artists, Albums, LyricSearch, PlaylistSearch };
}

void Library::openSearchDraft ( int index, const QLineEdit& from )
{
    if ( index < 0 || index >= int ( std::size ( order ) ) )
        return;
    const int cursor = from.cursorPosition ();
    const int anchor = from.hasSelectedText ()
                         ? ( cursor == from.selectionStart () ? from.selectionEnd () : from.selectionStart () )
                         : cursor;
    // Moving the draft is not a submission. Neither a previous matching
    // search session nor a pasted share link should start a request.
    music.reset ();
    navigate ( Page::Search, from.text (), order[ index ] );
    search->setSelection ( anchor, cursor - anchor );
}

void Library::setupSearch ()
{
    if ( searchTabs )
        return;
    // Create the extra controls only when the user opens Search.
    // The style already reserves 28 px for the menu arrow in the text rectangle.
    scope->setStyleSheet ( "QComboBox#searchScope {padding-right:4px;}" );
    auto* column = static_cast<QVBoxLayout*> ( browser->layout () );
    search->setFixedHeight ( 43 );
    search->setFont ( textFont ( 15, QFont::Medium ) );
    search->setAccessibleName ( QStringLiteral ( "搜索内容" ) );
    search->setToolTip ( QStringLiteral ( "输入关键词或 Spotify 分享链接，回车打开，↓ 浏览结果" ) );
    search->addAction ( actionIcon ( "search" ), QLineEdit::LeadingPosition );
    search->setStyleSheet (
        "QLineEdit{color:#fff;background:#17201e;border:1px solid #435a50;"
        "border-radius:21px;padding:0 13px;}QLineEdit:hover{background:#202d28;}"
        "QLineEdit:focus{border:2px solid #cdf7e0;padding:0 12px;}"
    );
    auto* submit = browser->findChild<QPushButton*> ( "searchSubmit" );
    submit->setFixedHeight ( 42 );
    submit->setCursor ( Qt::PointingHandCursor );
    submit->setToolTip ( QStringLiteral ( "搜索    Enter" ) );
    submit->setStyleSheet (
        "QPushButton{color:white;background:#126844;border:1px solid #398563;outline:0;"
        "border-radius:21px;padding:0 15px;font-weight:600;}"
        "QPushButton:hover{background:#168854;}QPushButton:focus{border-color:#cdf7e0;}"
    );
    searchTabs = new QWidget ( browser );
    searchTabs->setObjectName ( "searchTabs" );
    auto* row = new QHBoxLayout ( searchTabs );
    row->setContentsMargins ( 0, 0, 0, 0 );
    row->setSpacing ( 7 );
    const QStringList labels{
        QStringLiteral ( "歌曲" ),
        QStringLiteral ( "歌词" ),
        QStringLiteral ( "专辑" ),
        QStringLiteral ( "艺人" ),
        QStringLiteral ( "全部" ),
        QStringLiteral ( "歌单" )
    };
    const QStringList
         ids{ "searchTracks", "searchLyrics", "searchAlbums", "searchArtists", "searchAll", "searchPlaylists" };
    auto shortcut = [ this ] ( QKeySequence sequence, QWidget* target, auto action )
    {
        auto* key = new QShortcut ( sequence, target );
        key->setContext ( Qt::WidgetWithChildrenShortcut );
        connect ( key, &QShortcut::activated, this, action );
    };
    for ( int mode : order )
    {
        auto* chip = new QPushButton ( labels[ mode ], searchTabs );
        chip->setObjectName ( ids[ mode ] );
        chip->setCheckable ( true );
        chip->setAutoExclusive ( true );
        chip->setCursor ( Qt::PointingHandCursor );
        chip->setFixedSize ( 57, 33 );
        chip->setStyleSheet (
            "QPushButton{background:#2b3935;color:#effbf3;padding:0;font-size:14px;outline:0;"
            "border:1px solid #45524c;border-radius:16px;}"
            "QPushButton:hover{background:#3c5048;}QPushButton:checked{color:#0b2014;"
            "background:#f1fcf5;border-color:#f1fcf5;font-weight:600;}"
            "QPushButton:focus{border:2px solid #48d399;}"
        );
        const auto key = QString ( "Alt+%1" ).arg ( searchChoices.size () + 1 );
        chip->setToolTip ( labels[ mode ] + "    " + key );
        shortcut (
            QKeySequence ( key ),
            browser,
            [ this, mode ]
            {
                if ( active == Page::Search )
                    scope->setCurrentIndex ( mode );
            }
        );
        connect (
            chip,
            &QPushButton::clicked,
            this,
            [ this, mode ]
            {
                scope->setCurrentIndex ( mode );
            }
        );
        row->addWidget ( chip );
        searchChoices << chip;
    }
    row->addStretch ();
    searchBrand = new QLabel ( QStringLiteral ( "Spotify" ), searchTabs );
    searchBrand->setFont ( textFont ( 14, QFont::Bold ) );
    searchBrand->setAlignment ( Qt::AlignCenter );
    row->addWidget ( searchBrand );
    column->insertWidget ( column->indexOf ( sources ), searchTabs );
    searchWelcome = new QWidget ( browser );
    searchWelcome->setSizePolicy ( QSizePolicy::Ignored, QSizePolicy::Ignored );
    searchWelcome->setObjectName ( "searchWelcome" );
    searchWelcome->setStyleSheet ( "#searchWelcome{background:rgba(10,19,17,224);border-radius:14px;}" );
    auto* welcomeLayout = new QVBoxLayout ( searchWelcome );
    welcomeLayout->setContentsMargins ( 9, 4, 9, 4 );
    welcomeLayout->setSpacing ( 12 );
    welcomeLayout->addStretch ();
    auto caption = [ this, welcomeLayout ] ( const QString& name, const QString& text, int px, QFont::Weight weight )
    {
        auto* label = new QLabel ( text, searchWelcome );
        label->setObjectName ( name );
        label->setFont ( textFont ( px, weight ) );
        label->setAlignment ( Qt::AlignCenter );
        label->setStyleSheet ( px > 15 ? "color:#f6fbfa;" : "color:#baccc4;" );
        welcomeLayout->addWidget ( label );
        return label;
    };
    auto*   symbol = caption ( "connectArt", {}, 14, QFont::Normal );
    QPixmap icon ( 128, 128 );
    icon.fill ( Qt::transparent );
    QPainter p ( &icon );
    p.setRenderHint ( QPainter::Antialiasing );
    p.setPen ( Qt::NoPen );
    p.setBrush ( QColor ( "#174a36" ) );
    p.drawEllipse ( icon.rect () );
    drawGlyph ( p, "headphones", QRectF ( 30, 30, 68, 68 ), QColor ( "#81f7b1" ) );
    p.end ();
    icon.setDevicePixelRatio ( 2 );
    symbol->setPixmap ( icon );
    caption ( "connectTitle", QStringLiteral ( "在 Spotify 搜索音乐" ), 22, QFont::Bold );
    caption ( "connectInfo", {}, 14, QFont::Normal );
    auto* actions = new QHBoxLayout;
    actions->setSpacing ( 12 );
    actions->addStretch ();
    for ( bool account : { true, false } )
    {
        auto* button = new QPushButton (
            account ? QStringLiteral ( "连接 Spotify" ) : QStringLiteral ( "搜索歌词" ),
            searchWelcome
        );
        button->setObjectName ( account ? "searchConnect" : "searchInstead" );
        button->setFixedSize ( account ? 126 : 108, 40 );
        button->setCursor ( Qt::PointingHandCursor );
        button->setStyleSheet ( QStringLiteral (
            "QPushButton{background:%1;color:%2;border-radius:20px;outline:0;"
            "border:1px solid %3;padding:0;font-weight:600;}QPushButton:hover{background:%4;}"
            "QPushButton:focus{border:2px solid white;}"
        )
                .arg (
                    account ? "#47e28f" : "#263630",
                    account ? "#10271c" : "white",
                    account ? "#47e28f" : "#4c6259",
                    account ? "#81f4b5" : "#42574f"
                ) );
        actions->addWidget ( button );
        connect (
            button,
            &QPushButton::clicked,
            this,
            [ this, account ]
            {
                if ( account )
                    play.connection ().showSpotifySettings ( this );
                else
                    scope->setCurrentIndex ( LyricSearch );
            }
        );
    }
    actions->addStretch ();
    welcomeLayout->addLayout ( actions );
    welcomeLayout->addStretch ();
    column->insertWidget ( column->indexOf ( results ), searchWelcome, 1 );
    overview = new SearchView ( look, service, browser );
    overview->hide ();
    column->insertWidget ( column->indexOf ( results ), overview, 1 );
    connect ( service, &SpotifyClient::overviewReady, this, &Library::receiveOverview );
    connect ( overview, &SearchView::activated, this, &Library::playItem );
    connect ( overview, &SearchView::artistRequested, this, &Library::openArtists );
    connect ( overview, &SearchView::options, this, &Library::itemActions );
    connect ( overview, &SearchView::queued, this, &Library::enqueue );
    connect ( overview, &SearchView::focusField, this, &Library::focusSearch );
    connect ( overview, &SearchView::more, scope, &QComboBox::setCurrentIndex );
    shortcut (
        Qt::Key_Down,
        search,
        [ this ]
        {
            focusResults ();
        }
    );
    auto step = [ this ] ( int direction )
    {
        if ( active != Page::Search )
            return;
        const int count = int ( searchChoices.size () );
        for ( int i = 0; i < count; ++i )
            if ( order[ i ] == currentScope )
            {
                scope->setCurrentIndex ( order[ ( i + direction + count ) % count ] );
                return;
            }
    };
    shortcut (
        QKeySequence ( "Ctrl+Tab" ),
        browser,
        [ step ]
        {
            step ( 1 );
        }
    );
    shortcut (
        QKeySequence ( "Ctrl+Shift+Tab" ),
        browser,
        [ step ]
        {
            step ( -1 );
        }
    );
}

void Library::layoutSearch ()
{
    if ( !searchTabs )
        return;
    const bool page  = active == Page::Search;
    const bool tiny  = width () < 350 || height () < 345;
    const bool mixed = page && showingOverview;
    const bool login = page && !linked && currentScope != LyricSearch;
    heading->setVisible ( !page );
    scope->setVisible ( page && tiny );
    searchTabs->setVisible ( page && !tiny );
    results->setVisible ( !mixed && !login );
    searchWelcome->setVisible ( login );
    if ( login )
    {
        searchWelcome->findChild<QLabel*> ( "connectArt" )->setVisible ( height () > 409 );
        auto* info = searchWelcome->findChild<QLabel*> ( "connectInfo" );
        info->setText (
            height () > 305 ? QStringLiteral ( "连接后可查找歌曲、艺人、专辑和歌单。\n搜索歌词无需连接 Spotify。" )
                            : QStringLiteral ( "搜索歌词无需连接 Spotify。" )
        );
        info->setVisible ( height () >= 250 );
    }
    overview->setVisible ( mixed );
    if ( !page )
        return;
    const int index = currentScope;
    if ( index != LyricSearch && !listing.items.isEmpty () )
        status->hide ();
    const auto detail = width () >= 685 && !listing.items.isEmpty () && index != LyricSearch
                          ? status->text () + QStringLiteral ( "    ·    " )
                          : QString ();
    searchBrand->setText ( detail + QStringLiteral ( "Spotify" ) );
    const int chipWidth = qBound ( 43, ( width () - 24 ) / int ( searchChoices.size () ) - 7, 57 );
    for ( int i = 0; i < searchChoices.size (); ++i )
    {
        searchChoices[ i ]->setFixedWidth ( chipWidth );
        if ( order[ i ] == index )
            searchChoices[ i ]->setChecked ( true );
    }
    searchBrand->setVisible ( width () >= 525 && index != LyricSearch );
    const auto style = look.light ? QStringLiteral ( "color:#365549;background:transparent;" )
                                  : QStringLiteral ( "color:#cae3d6;background:transparent;" );
    if ( searchBrand->styleSheet () != style )
        searchBrand->setStyleSheet ( style );
    if ( index == AllMusic )
        search->setPlaceholderText (
            width () < 540 ? QStringLiteral ( "搜音乐或粘贴链接" )
                           : QStringLiteral ( "搜索歌曲、艺人、专辑、歌单或粘贴 Spotify 链接" )
        );
    else if ( index == PlaylistSearch )
        search->setPlaceholderText ( QStringLiteral ( "输入歌单名称" ) );
    else if ( index == LyricSearch )
        search->setPlaceholderText (
            tiny ? QStringLiteral ( "歌名 / 艺人" ) : QStringLiteral ( "歌名，或 歌名 / 艺人" )
        );
    else
    {
        const auto prompt = index == Artists ? QStringLiteral ( "输入艺人名" )
                          : index == Albums  ? QStringLiteral ( "输入专辑名或艺人" )
                                             : QStringLiteral ( "输入曲名或艺人" );
        search->setPlaceholderText ( tiny ? prompt : prompt + QStringLiteral ( "，按回车搜索" ) );
    }
    if ( auto* submit = browser->findChild<QPushButton*> ( "searchSubmit" ) )
        submit->setFixedWidth ( width () < 530 ? 43 : 91 );
}

void Library::rememberSearch ()
{
    if ( active != Page::Search || !music || currentScope == LyricSearch || searching )
        return;
    auto& pos = music->positions[ currentScope ];
    if ( showingOverview )
        pos = { 0, 0, overview->verticalScrollBar ()->value (), overview->selection () };
    else if ( !listing.items.isEmpty () || ( offset && music->pages.contains ( currentScope * 1000 + offset ) ) )
        pos = { offset, results->currentRow (), results->verticalScrollBar ()->value (), {} };
}

void Library::focusResults ()
{
    if ( showingOverview )
        overview->focusResults ( overview->selection () );
    else if ( results->count () )
    {
        if ( results->currentRow () < 0 )
            results->setCurrentRow ( 0 );
        results->setFocus ( Qt::TabFocusReason );
    }
}

void Library::switchScope ( int mode )
{
    if ( active != Page::Search )
        return;
    rememberSearch ();
    currentScope = mode;
    // The in-flight combined response also satisfies any first-page music tab.
    const bool same = linked && music && music->term == search->text ().trimmed ();
    if ( same && searching && waitingScope == AllMusic && mode != LyricSearch )
    {
        adjustBrowser ();
        return;
    }
    refreshSearch ();
    if ( same && mode != LyricSearch )
    {
        offset = music->positions.value ( mode ).offset;
        if ( !restoreSearch ( true ) )
            query ();
    }
    else
    {
        search->setFocus ( Qt::ShortcutFocusReason );
    }
}

void Library::receiveOverview ( const SpotifyOverview& result )
{
    if ( !linked || active != Page::Search || !searching || waitingScope != AllMusic || currentScope == LyricSearch
         || !music || music->term != search->text ().trimmed () )
        return;
    waitingScope    = -1;
    searching       = false;
    music->overview = result;
    music->revision = ++searchRevision;
    music->pages.clear ();
    music->positions.clear ();
    music->pages.insert ( Songs * 1000, result.tracks );
    music->pages.insert ( Artists * 1000, result.artists );
    music->pages.insert ( Albums * 1000, result.albums );
    // An omitted section is not proof that a separate playlist search is empty.
    if ( !result.playlists.items.isEmpty () || result.playlists.total >= 0 || result.playlists.nextOffset >= 0 )
        music->pages.insert ( PlaylistSearch * 1000, result.playlists );
    offset = 0;
    if ( !restoreSearch ( false ) )
        query ();
}

bool Library::restoreSearch ( bool focus )
{
    if ( !linked || !music || currentScope == LyricSearch || music->term != search->text ().trimmed () )
        return false;
    const int  key = currentScope * 1000 + offset;
    const bool all = currentScope == AllMusic;
    if ( all ? !music->revision : !music->pages.contains ( key ) )
        return false;
    if ( searching )
        service->cancelList ();
    waitingScope = -1;
    searching    = false;
    searchHint.clear ();
    const auto pos  = music->positions.value ( currentScope );
    showingOverview = all && !music->overview.empty ();
    if ( all )
    {
        listing = {};
        results->clear ();
        if ( showingOverview )
        {
            overview->display ( music->overview, music->revision );
            showInfo ( {} );
        }
        else
        {
            searchHint = QStringLiteral ( "没有找到匹配项，试试缩短关键词" );
            showInfo ( QStringLiteral ( "没有找到结果" ) );
        }
        adjustBrowser ();
        if ( showingOverview )
        {
            if ( focus )
                overview->focusResults ( pos.key );
            overview->verticalScrollBar ()->setValue ( pos.scroll );
        }
    }
    else
    {
        searching = true;
        viewTracks ( music->pages.value ( key ) );
        if ( pos.offset == offset )
            restoreRow ( pos.row, pos.scroll );
        if ( focus )
            focusResults ();
    }
    return true;
}
} // namespace Lyrics
