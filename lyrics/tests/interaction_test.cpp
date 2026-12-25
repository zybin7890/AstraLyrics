#include "window.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QTabWidget>
#include <QToolButton>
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
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScreen>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <algorithm>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
using namespace Lyrics;

class PaintTrace final : public QObject {
public:
    QElapsedTimer time;
    QList<qint64> stamps;
    bool eventFilter(QObject *,QEvent *event) override
    {
        if (event->type()==QEvent::Paint) stamps.push_back(time.nsecsElapsed());
        return false;
    }
    void start() { stamps.clear();time.start(); }
};

class LyricInteractionTest final : public QObject {
    Q_OBJECT
    QTemporaryDir temporary;
    QString captures=qEnvironmentVariable("ASTRA_LYRICS_CAPTURE");
    std::unique_ptr<Window> main;
    QJsonObject stats;
    QWidget *component(const QString &name) const { return main->findChild<QWidget *>(name); }
    void snapshot(QWidget &widget,const QString &name)
    {
        if (captures.isEmpty()) return;
        QCoreApplication::processEvents();
        auto pix=widget.grab();
        QVERIFY(!pix.isNull());
        QVERIFY(pix.save(QDir(captures).filePath(name+".png")));
    }
    void click(const QString &name)
    {
        auto *b=component(name);
        QVERIFY2(b,qPrintable(name));
        QVERIFY2(b->isVisible(),qPrintable(name+" hidden"));
        QVERIFY2(b->isEnabled(),qPrintable(name+" disabled"));
        QTest::mouseClick(b,Qt::LeftButton);
        QCoreApplication::processEvents();
    }
    void write(const QString &name,const QByteArray &data)
    {
        QFile file(temporary.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(data),data.size());
    }
    static void processFor(int ms)
    {
        QEventLoop loop;
        QTimer timer;
        timer.setTimerType(Qt::PreciseTimer);
        timer.setSingleShot(true);
        QObject::connect(&timer,&QTimer::timeout,&loop,&QEventLoop::quit);
        timer.start(ms);
        loop.exec();
    }
private slots:
    void initTestCase()
    {
        QVERIFY(temporary.isValid());
        if (!captures.isEmpty()) QVERIFY(QDir().mkpath(captures));
        QCoreApplication::setApplicationName("AstraLyricsInteractionTest");
        QCoreApplication::setOrganizationName("AstraSuiteTests");
        QApplication::setWindowIcon(QIcon(":/astra/app.png"));
        QSettings initial(temporary.filePath("ui.ini"),QSettings::IniFormat);
        initial.setValue("lyrics/folder",temporary.path());
        initial.sync();
        PaintTrace trace;
        trace.start();
        applyPalette();
        stats["paletteReadyMs"]=trace.time.nsecsElapsed()/1e6;
        main=std::make_unique<Window>(temporary.filePath("ui.ini"));
        stats["windowConstructedMs"]=trace.time.nsecsElapsed()/1e6;
        main->setAttribute(Qt::WA_ShowWithoutActivating);
        main->installEventFilter(&trace);
        main->resize(1150,754);
        main->show();
        stats["showReturnedMs"]=trace.time.nsecsElapsed()/1e6;
        QVERIFY(QTest::qWaitForWindowExposed(main.get()));
        QTRY_VERIFY(!trace.stamps.isEmpty());
        stats["firstPaintMs"]=trace.stamps.first()/1e6;
        stats["devicePixelRatio"]=main->devicePixelRatioF();
        stats["screenHz"]=main->screen()->refreshRate();
        stats["platform"]=QGuiApplication::platformName();
        stats["qt"]=qVersion();
        stats["width"]=main->width();
        stats["height"]=main->height();
        QVERIFY(component("library")->isVisible());
        QVERIFY(component("homeAction")->isVisible());
        snapshot(*main,"01-home");
    }
    void followAndSidebar()
    {
        auto &play=main->transport();
        QVERIFY(!play.connection().isEnabled());
        write("海上工作室 - 灯岛.lrc","[00:01.00]灯亮了\n[00:02.00]泛起微光");
        write("海上工作室 - 灯岛.tr.lrc","[00:01.00]A beacon\n[00:02.00]A glimmer");
        MediaTrack t;
        t.available=true;
        t.title=QStringLiteral("灯岛");
        t.artist=QStringLiteral("海上工作室");
        t.source="Spotify test";
        t.duration=68000;
        t.position=1830;
        t.canSeek=true;
        t.canToggle=true;
        play.connection().updated(t);
        QCOMPARE(play.currentLine(),0);
        QCOMPARE(play.position(),1830);
        QCOMPARE(play.document().lines.first().translation,"A beacon");
        QVERIFY(component("library")->isVisible());
        QVERIFY(component("lyricsCanvas")->isVisible());
        QVERIFY(!component("lyricsCanvas")->geometry().intersects(component("library")->geometry()));
        play.setOffset(220);
        QCOMPARE(play.currentLine(),1);
        t.playing=true;
        play.connection().updated(t);
        processFor(48);
        QVERIFY(play.position()>1860);
        t.position=7110;
        t.playing=false;
        t.title=QStringLiteral("灯岛之二");
        play.connection().updated(t);
        QCOMPARE(play.offset(),0);
        QVERIFY(play.document().lines.isEmpty());
        QCOMPARE(play.position(),7110);
        QVERIFY(component("emptyLookup")->isVisible());
        snapshot(*main,"12-no-match");
        play.openLyrics(temporary.filePath("海上工作室 - 灯岛.lrc"));
        QVERIFY(play.track().available);
        t.title=QStringLiteral("灯岛");
        play.connection().updated(t);
        QCOMPARE(play.offset(),220);
        t.title=QStringLiteral("灯岛之二");
        play.connection().updated(t);
        QVERIFY(!play.document().lines.isEmpty());
        // Inject candidates synchronously before the delayed network request can start.
        auto *automatic=main->findChild<LyricsLookup *>("automaticLookup");
        QVERIFY(automatic);
        QSettings settings(temporary.filePath("ui.ini"),QSettings::IniFormat);
        settings.setValue("lyrics/online",true);
        t.title=QStringLiteral("海风吹过信箱");
        play.connection().updated(t);
        settings.setValue("lyrics/online",false);
        const auto valid=LyricMatch{t.title,t.artist,{},"[00:01.20]信箱\n[00:01.20]Mailbox","Test",t.duration,true};
        auto otherArtist=valid, otherDuration=valid;
        otherArtist.artist="Other";
        otherArtist.text="[00:01.20]Artist mismatch";
        otherDuration.duration+=5000;
        otherDuration.text="[00:01.20]Duration mismatch";
        automatic->finished({otherArtist,otherDuration,valid},{});
        QVERIFY(!play.document().lines.isEmpty());
        QCOMPARE(play.document().lines.front().translation,"Mailbox");
        QCOMPARE(play.lyricSource(),"Test");
        if (auto *notice=main->findChild<QLabel *>("timingNotice")) notice->hide();
        click("closePanel");
        QVERIFY(!component("lyricsCanvas")->isVisible());
        play.connection().updated(MediaTrack{});
        QVERIFY(play.document().lines.isEmpty());
        QVERIFY(component("homeAction")->isVisible());
    }
    void albumAndAnimation()
    {
        click("homeAction");
        auto &play=main->transport();
        QCOMPARE(play.mode(),Playback::Mode::Sample);
        QCOMPARE(play.title(),QStringLiteral("潮汐来信"));
        QCOMPARE(play.currentLine(),5);
        QVERIFY(play.document().hasWords());
        QVERIFY(play.document().hasTranslation());
        QVERIFY(!play.playing());
        QVERIFY(!play.cover().isNull());
        auto *canvas=main->findChild<Canvas *>();
        QVERIFY(canvas && canvas->isVisible());
        QVERIFY(canvas->rectFor(5).center().y() > 100.);
        snapshot(*main,"02-immersive");
        PaintTrace paint;
        canvas->installEventFilter(&paint);
        play.seek(31100);
        paint.start();
        click("play");
        QVERIFY(play.playing());
        const bool perf=qEnvironmentVariableIsSet("ASTRA_LYRICS_BENCHMARK");
        processFor(perf ? 7150 : 1440);
        canvas->removeEventFilter(&paint);
        click("play");
        QVERIFY(!play.playing());
        QVERIFY(play.currentLine()>=6);
        QVERIFY(paint.stamps.size()>=6);
        QList<double> deltas;
        for (int i=1;i<paint.stamps.size();++i)
            deltas.append((paint.stamps[i]-paint.stamps[i-1])/1e6);
        std::sort(deltas.begin(),deltas.end());
        stats["canvasPaintCount"]=paint.stamps.size();
        stats["sampleMs"]=(paint.stamps.last()-paint.stamps.first())/1e6;
        stats["paintGapP50Ms"]=deltas[deltas.size()/2];
        stats["paintGapP95Ms"]=deltas[qFloor((deltas.size()-1)*.95)];
        stats["paintGapMaxMs"]=deltas.last();
        stats["paintGapP99Ms"]=deltas[qFloor((deltas.size()-1)*.99)];
        stats["gapsOver33ms"]=int(std::count_if(deltas.cbegin(),deltas.cend(),[](double d){return d>33.0;}));
        stats["songPositionMs"]=play.position();
        stats["lastActiveLine"]=play.currentLine();
        const int target=play.currentLine()+1;
        processFor(690);
        auto point=canvas->rectFor(target).center().toPoint();
        QCOMPARE(canvas->indexUnder(point),target);
        QTest::mouseClick(canvas,Qt::LeftButton,Qt::NoModifier,point);
        QCOMPARE(play.currentLine(),target);
        click("translate");
        QVERIFY(!static_cast<QAbstractButton *>(component("translate"))->isChecked());
        click("translate");
        QVERIFY(static_cast<QAbstractButton *>(component("translate"))->isChecked());
        QTest::keyClick(canvas,Qt::Key_BracketRight);
        QCOMPARE(play.offset(),100);
        QTest::keyClick(canvas,Qt::Key_BracketLeft);
        QCOMPARE(play.offset(),0);
        component("seek")->setFocus();
        const int x=component("seek")->width()/2;
        QTest::mouseClick(component("seek"),Qt::LeftButton,Qt::NoModifier,QPoint(x,10));
        QVERIFY(qAbs(play.position()-play.duration()/2)<500);
    }
    void layoutsAndNavigation()
    {
        if (auto *notice=main->findChild<QLabel *>("timingNotice")) notice->hide();
        main->transport().seek(28500);
        main->showSong(false);
        QVERIFY(component("spotifyLyrics")->isVisible());
        snapshot(*main,"03-spotify");
        click("spotifyLyrics");
        QVERIFY(component("library")->isVisible());
        QVERIFY(component("globalSearch")->isVisible());
        click("nowPanel");
        QVERIFY(component("lyricsCanvas")->isVisible());
        snapshot(*main,"12-sidebar");
        click("closePanel");
        click("nav1");
        QVERIFY(component("searchQuery")->isVisible());
        auto *scope=main->findChild<QComboBox *>("searchScope");
        scope->setCurrentIndex(1);
        auto *priority=main->findChild<Sources *>("searchSources");
        QVERIFY(priority && priority->isVisible());
        auto *first=priority->findChild<QComboBox *>("priority1");
        first->setCurrentIndex(2);
        QCOMPARE(priority->order(),QStringList({"lrclib","netease","qq"}));
        first->setCurrentIndex(3);
        QCOMPARE(priority->order(),QStringList({"netease","qq"}));
        first->setCurrentIndex(2);
        snapshot(*main,"04-search");
        main->resize(397,615);
        QCoreApplication::processEvents();
        snapshot(*main,"04-search-small");
        click("nav0");
        snapshot(*main,"01-home-narrow");
        main->resize(1150,754);
        click("nav0");
        click("appleLyrics");
        QVERIFY(!component("library")->isVisible());
        main->resize(442,692);
        QCoreApplication::processEvents();
        QVERIFY(component("lyricsCanvas")->width()>330);
        QVERIFY(component("play")->geometry().intersects(main->rect()));
        snapshot(*main,"05-portrait");
        main->resize(390,460);
        QCoreApplication::processEvents();
        QVERIFY(component("lyricsCanvas")->height()>150);
        snapshot(*main,"06-small");
        main->resize(1150,754);
        main->showSong(true);
    }
    void homeAndMenu()
    {
        main->showHome();
        click("railToggle");
        QVERIFY(component("nav0")->width()<70);
        click("railToggle");
        QVERIFY(component("nav0")->width()>100);
        auto *service=main->transport().connection().spotify();
        QList<SpotifyItem> tracks,collections;
        for (int i=0;i<9;++i) {
            tracks<<SpotifyItem{QStringLiteral("测试曲目 %1").arg(i+1),QStringLiteral("测试艺人"),{},"spotify:track:test",{},1000};
            collections<<SpotifyItem{QStringLiteral("测试歌单 %1").arg(i+1),QStringLiteral("测试账户"),{},"spotify:playlist:test",{},0};
        }
        service->recentReady(tracks);
        service->playlistsReady(collections);
        QCoreApplication::processEvents();
        QVERIFY(component("recentItem0")->isVisible());
        QVERIFY(component("playlistItem0")->isVisible());
        QVERIFY(!component("recentItem0")->geometry().intersects(component("playlistItem0")->geometry()));
        snapshot(*main,"13-synthetic-shelves");
        service->recentReady({});
        service->playlistsReady({});
        QVERIFY(!component("recentItem0"));
        bool opened=false;
        QTimer::singleShot(90,this,[&]{
            if (auto *menu=qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
                opened=menu->actions().size()>6;
                snapshot(*menu,"14-menu");
                menu->close();
            }
        });
        click("menu");
        QVERIFY(opened);
        main->showSong(true);
    }
    void manualMatch()
    {
        main->showHome();
        auto *input=main->findChild<QLineEdit *>("globalSearch");
        QVERIFY(input && input->isVisible());
        QTest::keyClick(main.get(),Qt::Key_K,Qt::ControlModifier);
        input->setText(QStringLiteral("测试标题"));
        QTest::keyClick(input,Qt::Key_Return);
        auto *field=main->findChild<QLineEdit *>("searchQuery");
        QVERIFY(field && field->isVisible());
        QCOMPARE(field->text(),input->text());
        auto *lookup=main->findChild<LyricsLookup *>("manualLookup");
        QVERIFY(lookup);
        main->findChild<QComboBox *>("searchScope")->setCurrentIndex(1);
        lookup->finished({LyricMatch{"Title","Artist",{},"[00:00.000]小舟\n[00:00.000]Little boat","Fixture",3500,true}},{});
        auto *rows=main->findChild<QListWidget *>("libraryResults");
        QVERIFY(rows && rows->currentRow()==0);
        QVERIFY(rows->item(0)->text().contains("Fixture"));
        QTimer::singleShot(60,this,[]{
            if (auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget())) dialog->accept();
        });
        click("openResult");
        QCOMPARE(main->transport().mode(),Playback::Mode::Preview);
        QCOMPARE(main->transport().title(),"Title");
        QCOMPARE(main->transport().lyricSource(),"Fixture");
        QCOMPARE(main->transport().document().lines.first().translation,"Little boat");
        main->transport().sample();
        main->showSong(true);
    }
#ifdef Q_OS_WIN
    void nativeWindowTransitions()
    {
        if (QGuiApplication::platformName()!="windows") QSKIP("Requires a native Windows desktop");
        main->showHome();
        const auto hwnd=reinterpret_cast<HWND>(main->winId());
        main->setAttribute(Qt::WA_ShowWithoutActivating,false);
        QVERIFY(main->testAttribute(Qt::WA_QuitOnClose));
        QVERIFY(IsWindowVisible(hwnd));
        QVERIFY(GetWindow(hwnd,GW_OWNER)==nullptr);
        QVERIFY(!(GetWindowLongPtr(hwnd,GWL_EXSTYLE)&WS_EX_TOOLWINDOW));
        QVERIFY(!(GetWindowLongPtr(hwnd,GWL_STYLE)&WS_CHILD));
        QVERIFY(!main->isModal());
        const auto bounds=main->geometry();
        RECT rc{};
        QVERIFY(GetWindowRect(hwnd,&rc));
        QCOMPARE(SendMessageW(hwnd,WM_NCHITTEST,0,MAKELPARAM(rc.left+2,rc.top+2)),LRESULT(HTTOPLEFT));
        QCOMPARE(SendMessageW(hwnd,WM_NCHITTEST,0,MAKELPARAM(rc.right-2,rc.bottom-2)),LRESULT(HTBOTTOMRIGHT));
        click("maximize");
        QTRY_VERIFY(main->isMaximized() && IsZoomed(hwnd));
        QCOMPARE(main->geometry().size(),main->screen()->availableGeometry().size());
        click("maximize");
        QCOMPARE(main->geometry().size(),bounds.size());
        click("minimize");
        QTRY_VERIFY(IsIconic(hwnd));
        main->showNormal();
        QTRY_VERIFY(!IsIconic(hwnd) && IsWindowVisible(hwnd) && !main->isMinimized());
        QVERIFY(QTest::qWaitForWindowExposed(main.get()));
        click("maximize");
        QTRY_VERIFY(main->isMaximized() && IsZoomed(hwnd));
        main->transport().sample();
        main->showSong(true);
        click("fullscreen");
        QTRY_VERIFY(main->isFullScreen());
        click("fullscreen");
        QTRY_VERIFY(!main->isFullScreen() && main->isMaximized());
        click("maximize");
        QTRY_VERIFY(!main->isMaximized() && !IsZoomed(hwnd));
        QCOMPARE(main->geometry().size(),bounds.size());
        main->showHome();
        main->activateWindow();
        QTest::keyClick(main.get(),Qt::Key_K,Qt::ControlModifier);
        QTRY_COMPARE(main->focusWidget(),component("globalSearch"));
        main->showSong(true);
    }
#endif
    void wrapAndHighlight()
    {
        auto &play=main->transport();
        play.sample();
        main->showSong(true);
        main->resize(1150,754);
        play.seek(29200);
        processFor(690);
        snapshot(*main,"ly-active");
        play.seek(32100);
        processFor(145);
        snapshot(*main,"ly-scroll");
        auto *canvas=main->findChild<Canvas *>();
        QVERIFY(canvas);
        const QString text=QStringLiteral("雨停以后，路灯照在青石街道上");
        auto doc=play.document();
        auto &line=doc.lines[5];
        line.text=text;
        line.translation="After rain, lamplight rests on the stone street";
        line.words.clear();
        for (int n=0;n<text.size();++n)
            line.words.append({n,1,line.start+n*320,line.start+(n+1)*320});
        const auto start=line.start;
        play.useDocument(doc);
        play.seek(start+1550);
        processFor(690);
        const auto box=canvas->rectFor(5);
        QVERIFY(box.height()>130);
        QCOMPARE(canvas->indexUnder(box.center().toPoint()),5);
        snapshot(*main,"ly-wrap-1");
        play.seek(start+3150);
        processFor(50);
        snapshot(*main,"ly-wrap-2");
        main->resize(430,710);
        processFor(50);
        snapshot(*main,"ly-portrait");
        QVERIFY(canvas->rect().contains(canvas->rectFor(5).center().toPoint()));
        main->resize(390,460);
        processFor(50);
        snapshot(*main,"ly-small");
        // Exercise more than a half viewport of travel even at the smallest font.
        line.text=text.repeated(10);
        line.translation.clear();
        line.words.clear();
        for(int n=0;n<line.text.size();++n)
            line.words.append({n,1,start+n*30,start+(n+1)*30});
        play.useDocument(doc);
        play.seek(start+90);
        processFor(690);
        const auto first=canvas->rectFor(5);
        QVERIFY(first.height()>canvas->height());
        QVERIFY(first.top()>=0);
        snapshot(*main,"ly-tall-start");
        play.seek(start+4100);
        processFor(690);
        const auto last=canvas->rectFor(5);

        QVERIFY(last.bottom()<canvas->height());
        QVERIFY(first.top()-last.top()>canvas->height()/2.);
        QCOMPARE(play.currentLine(),5);
        QCOMPARE(canvas->indexUnder(canvas->rect().center()),5);
        snapshot(*main,"ly-tall-end");
        main->resize(1150,754);
        play.sample();
        main->showSong(true);
    }
    void floatingLyrics()
    {
        const QStringList windows={"desktop","island","dock"};
        for (int i=0;i<3;++i) {
            main->toggleFloating(i);
            Floating *f=nullptr;
            for (auto *w:QApplication::topLevelWidgets()) if (w->objectName()==windows[i]) f=qobject_cast<Floating *>(w);
            QVERIFY(f);
            QVERIFY(QTest::qWaitForWindowExposed(f));
            QVERIFY(f->windowFlags().testFlag(Qt::WindowStaysOnTopHint));
            f->setExpansion(0);
            snapshot(*f,"07-"+windows[i]);
            f->setExpansion(1.);
            snapshot(*f,"08-"+windows[i]+"-open");
            f->lock(true);
            QVERIFY(f->isLocked());
            QVERIFY(f->windowFlags().testFlag(Qt::WindowTransparentForInput));
            f->lock(false);
            QVERIFY(!f->isLocked());
            main->toggleFloating(i);
            QVERIFY(!f->isVisible());
        }
    }
    void editorAndSettings()
    {
        main->showSong(true);
        bool interacted=false;
        QTimer::singleShot(70,this,[&]{
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto *editor=dialog->findChild<QPlainTextEdit *>("lyricsSource");
            auto *apply=dialog->findChild<QPushButton *>("editorApply");
            auto *duet=dialog->findChild<QPushButton *>("editorDuet");
            if (!editor || !apply || !duet) {dialog->reject();return;}
            snapshot(*dialog,"09-editor");
            editor->setPlainText("[00:00.100]潮汐\n[00:02.000]远灯");
            QTest::mouseClick(duet,Qt::LeftButton);
            interacted=editor->toPlainText().contains("(100,");
            QTest::mouseClick(apply,Qt::LeftButton);
            if (dialog->isVisible()) dialog->reject();
        });
        click("edit");
        QVERIFY(interacted);
        QCOMPARE(main->transport().document().lines.size(),2);
        bool accepted=false;
        QTimer::singleShot(80,this,[&]{
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto *size=dialog->findChild<QSpinBox *>("lyricSize");
            auto *theme=dialog->findChild<QComboBox *>("theme");
            if (size && theme) {
                size->setValue(40);
                theme->setCurrentIndex(1);
                snapshot(*dialog,"10-appearance");
                auto *tabs=dialog->findChild<QTabWidget *>("settingsTabs");
                auto *autoLookup=dialog->findChild<QCheckBox *>("onlineLookup");
                auto *providers=dialog->findChild<Sources *>("autoSources");
                if (!tabs || !autoLookup || !providers || autoLookup->isChecked()) {dialog->reject();return;}
                tabs->setCurrentIndex(2);
                autoLookup->setChecked(true);
                providers->findChild<QComboBox *>("priority1")->setCurrentIndex(1);
                snapshot(*dialog,"10-sources");
                autoLookup->setChecked(false);
                accepted=true;
                dialog->accept();
            } else dialog->reject();
        });
        click("appearance");
        QVERIFY(accepted);
        QSettings settings(temporary.filePath("ui.ini"),QSettings::IniFormat);
        QCOMPARE(settings.value("appearance/size").toInt(),40);
        QCOMPARE(settings.value("appearance/theme").toInt(),1);
        QCOMPARE(Sources::read(settings,true),QStringList({"netease","qq","lrclib"}));
        QVERIFY(!settings.value("lyrics/online").toBool());
    }
    void localImport()
    {
        write("海岸.lrc","[ti:海岸]\n[00:01.00]海岸\n[00:02.00]静默");
        write("海岸.tr.lrc","[00:01.050]Shore\n[00:02.030]Silence");
        write("海岸.roma.lrc","[00:01.00]hai an\n[00:02.03]jing mo");
        QMimeData payload;
        payload.setUrls({QUrl::fromLocalFile(temporary.filePath("海岸.lrc"))});
        const auto position=main->rect().center();
        QDragEnterEvent entry(position,Qt::CopyAction,&payload,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(main.get(),&entry);
        QVERIFY(entry.isAccepted());
        QDropEvent drop(position,Qt::CopyAction,&payload,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(main.get(),&drop);
        QVERIFY(drop.isAccepted());
        auto &play=main->transport();
        QCOMPARE(play.mode(),Playback::Mode::Preview);
        QCOMPARE(play.document().lines[0].translation,"Shore");
        QCOMPARE(play.document().lines[1].phonetic,"jing mo");
        play.seek(1824);
        QCOMPARE(play.currentLine(),0);
        play.step(1);
        QCOMPARE(play.position(),2000);
        play.setOffset(200);
        play.openLyrics(temporary.filePath("海岸.lrc"));
        QCOMPARE(play.offset(),200);
        write("plain.txt","潮汐来信\n第二段");
        main->openFiles({temporary.filePath("plain.txt")});
        QVERIFY(!play.document().timed);
        QVERIFY(!play.canSeek());
        QVERIFY(!play.canPlay());
        QVERIFY(!play.connection().isEnabled());
        main->transport().sample();
        main->transport().seek(30000);
        main->showSong(true);
        bool ok=false;
        QTimer::singleShot(80,this,[&]{
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto *rows=dialog->findChild<QListWidget *>("shareRows");
            if (rows && rows->count()>4) {
                rows->item(4)->setSelected(true);
                snapshot(*dialog,"11-share");
                ok=true;
            }
            dialog->reject();
        });
        click("share");
        QVERIFY(ok);
    }
    void connectionDialog()
    {
        main->showHome();
        bool opened=false;
        QTimer::singleShot(80,this,[&]{
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto *login=dialog->findChild<QPushButton *>("login");
            opened=login && login->isVisible();
            if (opened) snapshot(*dialog,"15-spotify-connect");
            dialog->reject();
        });
        click("account");
        QVERIFY(opened);
        QVERIFY(!main->transport().connection().spotify()->connected());
    }
    void cleanupTestCase()
    {
        if (main) { main->close();main.reset(); }
        const auto data=QJsonDocument(stats).toJson();
        if (!captures.isEmpty()) {
            QFile out(QDir(captures).filePath("timing.json"));
            QVERIFY(out.open(QIODevice::WriteOnly));
            QCOMPARE(out.write(data),data.size());
        }
        qInfo().noquote()<<data;
    }
};
QTEST_MAIN(LyricInteractionTest)
#include "interaction_test.moc"
