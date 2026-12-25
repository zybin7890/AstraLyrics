#include "window.h"
#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QShortcut>
#include <QSplitter>
#include <QTextBlock>
#include <QVBoxLayout>

namespace Lyrics {
namespace {
const QString filters=QStringLiteral("歌词 (*.lrc *.elrc *.lys *.ll *.yrc *.qrc *.ttml *.srt *.vtt *.txt);;所有文件 (*)");
const QString exportFilters=QStringLiteral("增强 LRC (*.lrc);;标准 LRC (*.lrc);;Lyricify Syllable (*.lys);;SRT 字幕 (*.srt);;纯文本 (*.txt)");
QString safeName(QString title)
{
    title.replace(QRegularExpression(R"([/\\:*?"<>|])"),"_");
    return title.trimmed().isEmpty()?QStringLiteral("歌词"):title.left(150);
}
bool writeBytes(QWidget *parent,const QString &path,const QByteArray &bytes)
{
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly) && file.write(bytes)==bytes.size() && file.commit()) return true;
    QMessageBox::warning(parent,QStringLiteral("保存失败"),file.errorString());
    return false;
}
QString editorSource(const Document &doc)
{
    if (doc.timed && (doc.hasTranslation() || doc.hasPhonetic()) &&
        !doc.raw.contains("<tt") && !doc.raw.contains("-->") && !doc.raw.contains("(0,")) {
        if (doc.hasWords() && doc.raw.contains(QRegularExpression(R"(\(\d+,\d+)"))) return doc.raw;
        return doc.serialize(Format::EnhancedLrc);
    }
    return doc.raw;
}
QPushButton *button(const QString &icon,const QString &label,const QString &id={})
{
    auto *b=new QPushButton(actionIcon(icon),label);
    b->setObjectName(id);
    b->setAutoDefault(false);
    b->setCursor(Qt::PointingHandCursor);
    return b;
}
}

void Window::chooseLyrics(int mode)
{
    const auto title=mode==4?QStringLiteral("选择专辑封面"):mode==1?QStringLiteral("选择翻译"):
                     mode==2?QStringLiteral("选择注音"):mode==3?QStringLiteral("单独预览歌词"):QStringLiteral("导入歌词");
    auto path=QFileDialog::getOpenFileName(this,title,prefs.value("files/dir").toString(),
        mode==4?QStringLiteral("图片 (*.jpg *.jpeg *.png *.webp *.avif *.bmp)"):filters);
    if (path.isEmpty()) return;
    prefs.setValue("files/dir",QFileInfo(path).absolutePath());
    if (mode==1 || mode==2) {
        play.attachLyrics(path,mode==2);
        if (mode==1) look.translate=true;else look.phonetic=true;
        applyLook();
    } else if (mode==4) play.openFiles({path});
    else {
        play.openLyrics(path,mode==3);
        if (!play.document().lines.isEmpty()) showSong(previousSong==View::Apple);
    }
}

void Window::saveLyrics()
{
    const auto doc=play.document();
    if (doc.lines.isEmpty()) {toastText(QStringLiteral("请先导入歌词"));return;}
    const QString choices=doc.timed?exportFilters:QStringLiteral("纯文本 (*.txt)");
    QString selected=choices.section(";;",0,0);
    QString path=QFileDialog::getSaveFileName(this,QStringLiteral("导出歌词"),
        QDir(prefs.value("files/dir").toString()).filePath(safeName(play.title())+" - 歌词"),choices,&selected);
    if (path.isEmpty()) return;
    const int index=exportFilters.split(";;").indexOf(selected);
    const QList<Format> formats={Format::EnhancedLrc,Format::Lrc,Format::Syllable,Format::Srt,Format::Text};
    const QStringList extensions={".lrc",".lrc",".lys",".srt",".txt"};
    if (QFileInfo(path).suffix().isEmpty()) path+=extensions.value(index,".txt");
    const auto content=doc.serialize(formats.value(index,Format::Text),-play.offset(),true);
    if (writeBytes(this,path,content.toUtf8())) {
        prefs.setValue("files/dir",QFileInfo(path).absolutePath());
        toastText(QStringLiteral("已导出 · ")+QFileInfo(path).fileName());
    }
}

void Window::showEditor(int selected)
{
    QDialog dialog(this);
    dialog.setObjectName("trackEditor");
    dialog.setWindowTitle(QStringLiteral("曲目管理 · ")+play.title());
    dialog.resize(qMin(width()+50,960),qBound(490,height()-60,690));
    auto *v=new QVBoxLayout(&dialog);
    v->setContentsMargins(20,18,20,18);
    v->setSpacing(12);
    auto *header=new QHBoxLayout;
    auto *title=new QLabel(QStringLiteral("歌词编辑器"));
    title->setFont(textFont(23,QFont::Bold));
    header->addWidget(title);header->addStretch();
    auto *clock=new QLabel;
    clock->setFont(textFont(17,QFont::DemiBold));
    header->addWidget(clock);
    auto *playPause=button(play.playing()?"pause":"play",QStringLiteral("播放 / 暂停"),"editorPlayback");
    playPause->setEnabled(play.canPlay());
    header->addWidget(playPause);
    v->addLayout(header);
    auto *tools=new QHBoxLayout;
    auto *load=button("folder-open",QStringLiteral("导入"),"editorImport");
    auto *time=button("clock-3",QStringLiteral("标记当前行"),"editorStamp");
    auto *syllable=button("audio-lines",QStringLiteral("插入字轴"),"editorWord");
    auto *translation=button("languages",QStringLiteral("添加翻译"),"editorTranslation");
    auto *side=button("arrow-right",QStringLiteral("对唱换边"),"editorDuet");
    auto *harmony=button("mic",QStringLiteral("背景人声"),"editorHarmony");
    for (auto *b:{load,time,syllable,translation,side,harmony}) tools->addWidget(b);
    tools->addStretch();
    v->addLayout(tools);
    auto *split=new QSplitter;
    auto *source=new QPlainTextEdit;
    source->setObjectName("lyricsSource");
    source->setPlaceholderText(QStringLiteral("每行一句歌词。播放时按 Ctrl+Enter 标记当前行，再自动跳到下一行。"));
    source->setFont(textFont(16));
    source->setPlainText(editorSource(play.document()));
    auto *preview=new QListWidget;
    preview->setObjectName("editorPreview");
    preview->setAlternatingRowColors(true);
    preview->setUniformItemSizes(false);
    preview->setTextElideMode(Qt::ElideRight);
    split->addWidget(source);split->addWidget(preview);
    split->setStretchFactor(0,5);split->setStretchFactor(1,3);
    split->setSizes({535,340});
    v->addWidget(split,1);
    auto *message=new QLabel;
    message->setWordWrap(true);message->setTextFormat(Qt::PlainText);
    message->setStyleSheet("color:#bdcbc5;");
    v->addWidget(message);
    auto *commands=new QHBoxLayout;
    auto *save=button("save",QStringLiteral("另存原文"),"editorSave");
    auto *cancel=button("x",QStringLiteral("取消"));
    auto *apply=button("check",QStringLiteral("在主窗口中应用"),"editorApply");
    apply->setDefault(true);
    commands->addWidget(save);commands->addStretch();commands->addWidget(cancel);commands->addWidget(apply);
    v->addLayout(commands);
    Document parsed;
    QString savedPath;
    QString savedRaw;
    const QString identity=play.identity();
    auto refresh=[&]{
        int i=preview->currentRow();
        if (i<0) i=qMax(0,selected>=0?selected:play.currentLine());
        QString error;
        parsed=Document::parse(source->toPlainText(),&error);
        preview->clear();
        for (const auto &line:std::as_const(parsed.lines)) {
            QString row=parsed.timed?stamp(line.start)+"   ":QString();
            if (line.right) row+=QStringLiteral("右  ");
            if (line.harmony) row+=QStringLiteral("和声  ");
            row+=line.text.isEmpty()?QStringLiteral("···"):line.text;
            if (!line.translation.isEmpty()) row+="\n"+line.translation;
            auto *item=new QListWidgetItem(row,preview);
            item->setToolTip(row);
        }
        if (preview->count()) preview->setCurrentRow(qMin(i,preview->count()-1));
        message->setText(error.isEmpty()?QStringLiteral("%1 行 · %2    Ctrl+Enter 标记当前行，双击右侧歌词跳转。")
            .arg(parsed.lines.size()).arg(parsed.hasWords()?QStringLiteral("逐字"):parsed.timed?QStringLiteral("逐行"):QStringLiteral("未打轴")):error);
        apply->setEnabled(error.isEmpty());
        side->setEnabled(parsed.timed);harmony->setEnabled(parsed.timed);
    };
    auto stampLine=[&]{
        auto cursor=source->textCursor();
        const auto text=cursor.block().text();
        static const QRegularExpression tag(R"(^\s*(\[\d+:\d+(?:[.,]\d+)?\])*)");
        cursor.beginEditBlock();
        cursor.movePosition(QTextCursor::StartOfBlock);
        cursor.movePosition(QTextCursor::Right,QTextCursor::KeepAnchor,int(tag.match(text).capturedLength()));
        cursor.insertText("["+stamp(play.lyricPosition())+"]");
        cursor.movePosition(QTextCursor::NextBlock);
        cursor.endEditBlock();
        source->setTextCursor(cursor);source->setFocus();
    };
    QTimer delay;
    delay.setSingleShot(true);delay.setInterval(180);
    connect(&delay,&QTimer::timeout,&dialog,refresh);
    connect(source,&QPlainTextEdit::textChanged,&dialog,[&]{delay.start();});
    connect(time,&QPushButton::clicked,&dialog,stampLine);
    auto *shortcut=new QShortcut(QKeySequence("Ctrl+Return"),&dialog);
    connect(shortcut,&QShortcut::activated,&dialog,stampLine);
    connect(syllable,&QPushButton::clicked,&dialog,[&]{
        source->insertPlainText("<"+stamp(play.lyricPosition())+">");source->setFocus();
    });
    auto loadText=[&](bool supplement){
        auto path=QFileDialog::getOpenFileName(&dialog,QStringLiteral("打开歌词"),prefs.value("files/dir").toString(),filters);
        if (path.isEmpty()) return;
        QString error;
        auto other=Document::read(path,&error);
        if (!error.isEmpty()) {message->setText(error);return;}
        if (supplement) {
            refresh();
            if (!parsed.attach(other)) {message->setText(QStringLiteral("没有匹配到译文"));return;}
            source->setPlainText(parsed.serialize(Format::EnhancedLrc));look.translate=true;
        } else { source->setPlainText(other.raw);savedPath=path;savedRaw=other.raw; }
        prefs.setValue("files/dir",QFileInfo(path).absolutePath());
        refresh();
    };
    connect(load,&QPushButton::clicked,&dialog,[&]{loadText(false);});
    connect(translation,&QPushButton::clicked,&dialog,[&]{loadText(true);});
    auto role=[&](bool backing){
        refresh();
        const int row=preview->currentRow();
        if (row<0 || row>=parsed.lines.size() || !parsed.timed) return;
        auto &line=parsed.lines[row];
        if (backing) line.harmony=!line.harmony;else line.right=!line.right;
        source->setPlainText(parsed.serialize(Format::Syllable));
        refresh();
        preview->setCurrentRow(row);
        message->setText(QStringLiteral("对唱和背景人声已转换为 Lyricify Syllable 格式。可将原文另存为 .lys。"));
    };
    connect(side,&QPushButton::clicked,&dialog,[&]{role(false);});
    connect(harmony,&QPushButton::clicked,&dialog,[&]{role(true);});
    connect(preview,&QListWidget::itemActivated,&dialog,[&](QListWidgetItem *item){
        const auto i=preview->row(item);
        if (i>=0 && i<parsed.lines.size() && play.identity()==identity && parsed.timed)
            play.seek(parsed.lines[i].start-parsed.offset-play.offset());
    });
    connect(playPause,&QPushButton::clicked,&dialog,[&]{if (play.identity()==identity) play.toggle();});
    connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
    connect(save,&QPushButton::clicked,&dialog,[&]{
        auto path=QFileDialog::getSaveFileName(&dialog,QStringLiteral("另存歌词原文"),safeName(play.title()),
            QStringLiteral("LRC (*.lrc);;Lyricify Syllable (*.lys);;TTML (*.ttml);;原始文本 (*.txt);;所有文件 (*)"));
        if (path.isEmpty()) return;
        if (writeBytes(&dialog,path,source->toPlainText().toUtf8())) {
            savedRaw=source->toPlainText();savedPath=path;message->setText(QStringLiteral("已保存 · ")+path);
        }
    });
    connect(apply,&QPushButton::clicked,&dialog,[&]{
        refresh();
        if (identity!=play.identity()) {message->setText(QStringLiteral("曲目已切换。请先将当前内容另存为本地文件。"));return;}
        if (!parsed.lines.isEmpty()) dialog.accept();
    });
    QTimer display;
    auto clockTick=[&]{
        clock->setText(stamp(play.lyricPosition()));
        playPause->setIcon(actionIcon(play.playing()?"pause":"play"));
    };
    connect(&display,&QTimer::timeout,&dialog,clockTick);
    display.start(85);clockTick();refresh();
    if (dialog.exec()==QDialog::Accepted) {
        if (play.mode()==Playback::Mode::Follow && !play.track().available) {
            const auto title=parsed.title.isEmpty()?QStringLiteral("本地歌词"):parsed.title;
            const auto artist=parsed.artist;
            const auto length=parsed.length;
            play.useMatch(std::move(parsed),title,artist,length,QStringLiteral("本地编辑"));
        } else play.useDocument(std::move(parsed),savedRaw==source->toPlainText()?savedPath:QString());
        showSong(previousSong==View::Apple);
    }
}

void Window::showFind()
{
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("查找歌词"));
    dialog.resize(480,380);
    auto *layout=new QVBoxLayout(&dialog);
    auto *q=new QLineEdit;
    q->setPlaceholderText(QStringLiteral("输入原文、翻译或注音"));
    q->setClearButtonEnabled(true);
    auto *results=new QListWidget;
    layout->addWidget(q);layout->addWidget(results,1);
    auto *jump=button("search",QStringLiteral("定位到选中行"));
    jump->setDefault(true);
    layout->addWidget(jump);
    auto search=[&]{
        results->clear();
        const auto term=q->text().trimmed();
        const auto &doc=play.document();
        for (int i=0;i<doc.lines.size();++i) {
            const auto &line=doc.lines[i];
            if (!line.text.contains(term,Qt::CaseInsensitive) && !line.translation.contains(term,Qt::CaseInsensitive) &&
                !line.phonetic.contains(term,Qt::CaseInsensitive))continue;
            auto *item=new QListWidgetItem((doc.timed?stamp(line.start)+"   ":QString())+line.text,results);
            item->setData(Qt::UserRole,i);
        }
        if (results->count()>0) results->setCurrentRow(0);
    };
    connect(q,&QLineEdit::textChanged,&dialog,search);
    connect(&play,&Playback::lyricsChanged,&dialog,search);
    connect(jump,&QPushButton::clicked,&dialog,&QDialog::accept);
    connect(results,&QListWidget::itemActivated,&dialog,&QDialog::accept);
    search();
    if (dialog.exec()==QDialog::Accepted && results->currentItem()) canvas->showLine(results->currentItem()->data(Qt::UserRole).toInt());
}

void Window::showShare(int selected)
{
    const auto doc=play.document();
    if (doc.lines.isEmpty()) {toastText(QStringLiteral("请先导入歌词"));return;}
    const QImage image=album;
    const QString name=play.title(),artist=play.artist();
    QDialog dialog(this);
    dialog.setObjectName("shareLyrics");
    dialog.setWindowTitle(QStringLiteral("分享歌词"));
    dialog.resize(780,520);
    auto *layout=new QVBoxLayout(&dialog);
    layout->setContentsMargins(18,18,18,18);layout->setSpacing(14);
    auto *body=new QHBoxLayout;
    auto *items=new QListWidget;
    items->setSelectionMode(QAbstractItemView::ExtendedSelection);
    items->setObjectName("shareRows");
    auto *preview=new QLabel;
    preview->setAlignment(Qt::AlignCenter);
    preview->setMinimumWidth(295);
    preview->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    body->addWidget(items,1);body->addWidget(preview,1);
    layout->addLayout(body,1);
    auto *bar=new QHBoxLayout;
    auto *hint=new QLabel(QStringLiteral("按 Ctrl 或 Shift 多选"));
    auto *copy=button("copy",QStringLiteral("复制文字"),"shareText");
    auto *copyArt=button("image",QStringLiteral("复制图片"),"shareImage");
    auto *save=button("download",QStringLiteral("保存图片"),"shareSave");
    bar->addWidget(hint);bar->addStretch();bar->addWidget(copy);bar->addWidget(copyArt);bar->addWidget(save);
    layout->addLayout(bar);
    for (const auto &line:doc.lines) {
        auto *item=new QListWidgetItem(line.text.isEmpty()?QStringLiteral("···"):line.text,items);
        if (line.text.isEmpty()) item->setFlags(Qt::NoItemFlags);
    }
    int index=selected>=0?selected:qMax(0,play.currentLine());
    if (index<doc.lines.size()) items->setCurrentRow(index);
    QImage card;
    QString text;
    auto refresh=[&]{
        QStringList lines;
        for (int i=0;i<items->count();++i) if (items->item(i)->isSelected()) {
            const auto &line=doc.lines[i];
            if (!line.text.isEmpty()) lines<<line.text;
            if (look.translate && !line.translation.isEmpty()) lines<<line.translation;
        }
        text=lines.join('\n');
        copy->setEnabled(!text.isEmpty());
        const QFont font=textFont(45,QFont::Bold,look.family);
        QFontMetrics fm(font);
        int textHeight=0;
        for (const auto &line:lines) {
            textHeight+=fm.boundingRect(QRect(0,0,924,5000),Qt::TextWordWrap,line).height()+21;
            if (textHeight>3400) break;
        }
        const bool valid=!lines.isEmpty() && textHeight<=3400;
        save->setEnabled(valid);copyArt->setEnabled(valid);
        if (!valid) {
            preview->setText(lines.isEmpty()?QStringLiteral("选择需要分享的歌词"):QStringLiteral("文字过长，请减少选择的行数"));
            card={};return;
        }
        card=QImage(1080,qMax(820,textHeight+456),QImage::Format_RGB32);
        QPainter p(&card);
        p.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing|QPainter::SmoothPixmapTransform);
        Atmosphere bg;bg.setSource(image,look.theme);bg.paint(p,card.rect(),0,false);
        drawCover(p,QRectF(78,73,162,162),image,14);
        p.setPen(Qt::white);p.setFont(textFont(45,QFont::Bold));
        p.drawText(QRect(278,80,700,78),Qt::AlignVCenter,p.fontMetrics().elidedText(name,Qt::ElideRight,700));
        p.setFont(textFont(30,QFont::Medium));p.setPen(white(.72));
        p.drawText(QRect(278,154,700,61),Qt::AlignVCenter,p.fontMetrics().elidedText(artist,Qt::ElideRight,700));
        p.setPen(white(.2));p.drawLine(78,288,1002,288);
        int y=345+(card.height()-456-textHeight)/2;
        p.setFont(font);p.setPen(white());
        for (const auto &line:lines) {
            auto r=fm.boundingRect(QRect(78,y,924,5000),Qt::TextWordWrap,line);
            p.drawText(QRect(78,y,924,r.height()+6),Qt::TextWordWrap,line);
            y+=r.height()+21;
        }
        p.setPen(white(.72));p.setFont(textFont(25,QFont::DemiBold));
        p.drawText(QRect(78,card.height()-87,924,46),Qt::AlignRight|Qt::AlignVCenter,"Astra Lyrics");
        p.end();
        const qreal scale=preview->devicePixelRatioF();
        auto pix=QPixmap::fromImage(card.scaled(qRound(344*scale),qRound(410*scale),Qt::KeepAspectRatio,Qt::SmoothTransformation));
        pix.setDevicePixelRatio(scale);
        preview->setPixmap(pix);
    };
    connect(items,&QListWidget::itemSelectionChanged,&dialog,refresh);
    connect(copy,&QPushButton::clicked,&dialog,[&]{QApplication::clipboard()->setText(text);hint->setText(QStringLiteral("已复制文字"));});
    connect(copyArt,&QPushButton::clicked,&dialog,[&]{QApplication::clipboard()->setImage(card);hint->setText(QStringLiteral("已复制图片"));});
    connect(save,&QPushButton::clicked,&dialog,[&]{
        const auto path=QFileDialog::getSaveFileName(&dialog,QStringLiteral("保存图片"),safeName(name)+".png","PNG (*.png)");
        if (path.isEmpty()) return;
        QSaveFile file(path);
        if (file.open(QIODevice::WriteOnly) && card.save(&file,"PNG") && file.commit()) hint->setText(QStringLiteral("已保存图片"));
        else QMessageBox::warning(&dialog,QStringLiteral("保存失败"),file.errorString());
    });
    refresh();
    dialog.exec();
}
} // namespace Lyrics
