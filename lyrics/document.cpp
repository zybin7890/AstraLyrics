#include "document.h"

#include "timecode.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QXmlStreamReader>
#if defined( Q_OS_WIN )
#include <windows.h>
#elif defined( Q_OS_LINUX )
#include <iconv.h>
#endif

namespace Lyrics
{
namespace
{
constexpr qint64 maxBytes = 4 * 1024 * 1024;
constexpr qint64 maxTime  = 360'000'000;
constexpr int    maxLines = 24000;

qint64 timeOf ( QStringView s )
{
    auto bytes = s.toLatin1 ();
    return lyric_time_ms ( bytes.constData (), size_t ( bytes.size () ) );
}

qint64 xmlTime ( QStringView s )
{
    if ( !s.endsWith ( 's' ) )
        return timeOf ( s );
    const bool   ms = s.endsWith ( QStringLiteral ( "ms" ) );
    bool         ok = false;
    const double v  = s.chopped ( ms ? 2 : 1 ).toDouble ( &ok ) * ( ms ? 1.0 : 1000.0 );
    return ok && v >= 0 && v <= maxTime ? qRound64 ( v ) : -1;
}

QString decode ( const QByteArray& data )
{
    auto           encoding = QStringConverter::encodingForData ( data ).value_or ( QStringConverter::Utf8 );
    QStringDecoder decoder ( encoding, QStringConverter::Flag::Stateless );
    const QString  utf = decoder ( data );
    if ( !decoder.hasError () )
        return utf;
#if defined( Q_OS_WIN )
    // Many local LRC files predate UTF-8 and are saved as GBK.
    int length =
        MultiByteToWideChar ( 54936, MB_ERR_INVALID_CHARS, data.constData (), int ( data.size () ), nullptr, 0 );
    if ( length > 0 )
    {
        QString result ( length, Qt::Uninitialized );
        if ( MultiByteToWideChar (
                 54936,
                 MB_ERR_INVALID_CHARS,
                 data.constData (),
                 int ( data.size () ),
                 reinterpret_cast<wchar_t*> ( result.data () ),
                 length
             )
             == length )
            return result;
    }
#elif defined( Q_OS_LINUX )
    const auto cd = iconv_open ( "UTF-8", "GB18030" );
    if ( cd != iconv_t ( -1 ) )
    {
        size_t     in = data.size (), out = data.size () * 4 + 1;
        QByteArray converted ( qsizetype ( out ), Qt::Uninitialized );
        char *     dst = converted.data (), *src = const_cast<char*> ( data.constData () );
        const auto status = iconv ( cd, &src, &in, &dst, &out );
        iconv_close ( cd );
        if ( status != size_t ( -1 ) )
            return QString::fromUtf8 ( converted.constData (), dst - converted.data () );
    }
#endif
    return {};
}

void append ( Line& line, const QString& fragment, qint64 start, qint64 end )
{
    if ( fragment.isEmpty () )
        return;
    if ( start >= 0 && start <= maxTime && end >= start && end <= maxTime )
        line.words.append ( { int ( line.text.size () ), int ( fragment.size () ), start, end } );
    line.text += fragment;
}

void parseTags ( Line& line, const QString& body )
{
    static const QRegularExpression when ( R"(<(\d{1,6}:\d{1,2}(?:[.,]\d{1,9})?)>)" );
    auto                            matches = when.globalMatch ( body );
    qint64                          start   = line.start;
    qsizetype                       from    = 0;
    while ( matches.hasNext () )
    {
        auto   m    = matches.next ();
        qint64 stop = timeOf ( m.capturedView ( 1 ) );
        if ( stop < 0 )
            continue;
        append ( line, body.mid ( from, m.capturedStart () - from ), start, stop );
        from  = m.capturedEnd ();
        start = stop;
    }
    if ( !from )
        line.text = body;
    else if ( from < body.size () )
        append ( line, body.mid ( from ), start, start );
    else
        line.end = start;
}

bool parseSyllables ( const QString& s, Line& line, bool linesOnly )
{
    static const QRegularExpression header ( R"(^\[(?:(\d{1,9}),(\d{1,9})|([0-8]))\](.*)$)" );
    static const QRegularExpression timing ( R"(\((\d{1,9}),(\d{1,9})(?:,(\d+))?\))" );
    auto                            m = header.match ( s );
    if ( !m.hasMatch () )
        return false;
    const int property = m.captured ( 3 ).isEmpty () ? -1 : m.captured ( 3 ).toInt ();
    line.right         = property % 3 == 2;
    line.harmony       = property >= 6;
    const QString body = m.captured ( 4 );
    if ( property < 0 )
    {
        line.start = m.captured ( 1 ).toLongLong ();
        line.end   = m.captured ( 2 ).toLongLong () + ( linesOnly ? 0 : line.start );
    }
    auto      it       = timing.globalMatch ( body );
    qsizetype last     = 0;
    bool      yrc      = false;
    qint64    previous = -1, previousEnd = -1;
    while ( it.hasNext () )
    {
        auto tag = it.next ();
        if ( last == 0 )
            yrc = tag.capturedStart () == 0 && !tag.captured ( 3 ).isEmpty ();
        const qint64 start = tag.captured ( 1 ).toLongLong ();
        const qint64 end   = start + tag.captured ( 2 ).toLongLong ();
        append (
            line,
            body.mid ( last, tag.capturedStart () - last ),
            yrc ? previous : start,
            yrc ? previousEnd : end
        );
        previous    = start;
        previousEnd = end;
        last        = tag.capturedEnd ();
    }
    if ( yrc )
        append ( line, body.mid ( last ), previous, previousEnd );
    else
        line.text += body.mid ( last );
    if ( property >= 0 )
    {
        if ( line.words.isEmpty () )
            return false;
        line.start = line.words.front ().start;
        line.end   = line.words.back ().end;
    }
    const QString t = line.text.trimmed ();
    if ( property < 3
         && ( ( t.startsWith ( '(' ) && t.endsWith ( ')' ) ) || ( t.startsWith ( u'（' ) && t.endsWith ( u'）' ) ) ) )
        line.harmony = true;
    return true;
}

QString tagValue ( const QXmlStreamAttributes& attrs, const char* name )
{
    for ( const auto& a : attrs )
        if ( a.name () == QLatin1String ( name ) )
            return a.value ().toString ();
    return {};
}

bool parseTtml ( Document& doc )
{
    QXmlStreamReader xml ( doc.raw );
    struct Context
    {
        qint64  start = -1, end = -1;
        QString role;
        bool    timed = false;
    };
    QList<Context> spans;
    Line           lead, harmony;
    bool           inside = false;
    QString        firstAgent;
    while ( !xml.atEnd () )
    {
        const auto tok = xml.readNext ();
        if ( tok == QXmlStreamReader::DTD )
            return false;
        const auto name = xml.name ();
        if ( tok == QXmlStreamReader::StartElement )
        {
            const auto attrs = xml.attributes ();
            auto       start = xmlTime ( attrs.value ( u"begin" ) );
            auto       end   = xmlTime ( attrs.value ( u"end" ) );
            if ( start >= 0 && end < 0 && attrs.hasAttribute ( u"dur" ) )
                end = start + xmlTime ( attrs.value ( u"dur" ) );
            if ( name == u"p" )
            {
                lead          = Line{};
                harmony       = Line{};
                lead.start    = start;
                lead.end      = end;
                QString agent = tagValue ( attrs, "agent" );
                if ( firstAgent.isEmpty () )
                    firstAgent = agent;
                lead.right = harmony.right = !agent.isEmpty () && agent != firstAgent;
                harmony.harmony            = true;
                inside                     = true;
                spans.clear ();
                spans.append ( { start, end, {}, false } );
            }
            else if ( inside && name == u"span" )
            {
                const Context parent = spans.last ();
                QString       role   = tagValue ( attrs, "role" );
                spans.append (
                    { start < 0 ? parent.start : start,
                        end < 0 ? parent.end : end,
                        role.isEmpty () ? parent.role : role,
                        start >= 0 || parent.timed }
                );
            }
            else if ( inside && name == u"br" )
            {
                lead.text += u'\n';
            }
            else if ( !inside && name == u"title" )
            {
                doc.title = xml.readElementText ( QXmlStreamReader::SkipChildElements ).trimmed ();
            }
        }
        else if ( tok == QXmlStreamReader::Characters && inside )
        {
            const QString str = xml.text ().toString ();
            if ( str.contains ( '\n' ) && str.trimmed ().isEmpty () )
                continue;
            const auto& ctx = spans.last ();
            if ( ctx.role.contains ( "translation" ) )
                lead.translation += str;
            else if ( ctx.role.contains ( "roman" ) || ctx.role.contains ( "phonetic" ) )
                lead.phonetic += str;
            else
            {
                Line& target = ctx.role.contains ( "bg" ) ? harmony : lead;
                if ( ctx.timed )
                    append ( target, str, ctx.start, ctx.end );
                else
                    target.text += str;
            }
        }
        else if ( tok == QXmlStreamReader::EndElement && inside )
        {
            if ( name == u"span" && spans.size () > 1 )
                spans.removeLast ();
            if ( name == u"p" )
            {
                inside = false;
                if ( lead.start < 0 && !lead.words.isEmpty () )
                    lead.start = lead.words.first ().start;
                if ( lead.end < 0 && !lead.words.isEmpty () )
                    lead.end = lead.words.last ().end;
                if ( lead.start < 0 )
                    continue;
                if ( !lead.text.trimmed ().isEmpty () )
                    doc.lines.append ( lead );
                if ( !harmony.text.trimmed ().isEmpty () )
                {
                    harmony.start = harmony.words.isEmpty () ? lead.start : harmony.words.first ().start;
                    harmony.end   = harmony.words.isEmpty () ? lead.end : harmony.words.last ().end;
                    doc.lines.append ( harmony );
                }
            }
        }
        if ( doc.lines.size () > maxLines )
            return false;
    }
    return !xml.hasError () && !doc.lines.isEmpty ();
}

bool parseText ( Document& doc )
{
    static const QRegularExpression metadata (
        R"(^\[(ti|ar|al|by|offset|length|type|au|re|ve|la|id|kana|tool|language|encoding):([^\]]*)\]$)",
        QRegularExpression::CaseInsensitiveOption
    );
    static const QRegularExpression lrc ( R"(\[(\d{1,6}:\d{1,2}(?:[.,]\d{1,9})?)\])" );
    static const QRegularExpression interval ( R"(^([\d:,\.]+)\s+-->\s+([\d:,\.]+))" );
    static const QRegularExpression captionTag ( R"(</?(?:b|i|u|font|c|v|ruby|rt)(?:\s+[^>]*)?>)" );
    const QStringList               rows      = doc.raw.split ( '\n' );
    bool                            linesOnly = false;
    QStringList                     plain;
    for ( qsizetype row = 0; row < rows.size (); ++row )
    {
        QString s = rows.at ( row ).trimmed ();
        if ( s.isEmpty () )
            continue;
        if ( s.size () > 32768 || doc.lines.size () > maxLines || plain.size () > maxLines )
            return false;
        auto info = metadata.match ( s );
        if ( info.hasMatch () )
        {
            const auto key   = info.captured ( 1 ).toLower ();
            const auto value = info.captured ( 2 ).trimmed ();
            if ( key == "ti" )
                doc.title = value;
            else if ( key == "ar" )
                doc.artist = value;
            else if ( key == "al" )
                doc.album = value;
            else if ( key == "type" )
                linesOnly = value.compare ( "LyricifyLines", Qt::CaseInsensitive ) == 0;
            else if ( key == "length" )
                doc.length = qMax<qint64> ( 0, timeOf ( value ) );
            else if ( key == "offset" )
                doc.offset = qBound<qint64> ( -maxTime, value.toLongLong (), maxTime );
            continue;
        }
        auto caption = interval.match ( s );
        if ( caption.hasMatch () )
        {
            Line line;
            line.start = timeOf ( caption.capturedView ( 1 ) );
            line.end   = timeOf ( caption.capturedView ( 2 ) );
            while ( ++row < rows.size () && !rows.at ( row ).trimmed ().isEmpty () )
            {
                auto t = rows.at ( row ).trimmed ().remove ( captionTag );
                if ( line.text.isEmpty () )
                    line.text = t;
                else
                    line.translation += ( line.translation.isEmpty () ? QString () : QString ( "\n" ) ) + t;
            }
            if ( line.start >= 0 && line.end > line.start )
                doc.lines.append ( line );
            continue;
        }
        Line syllables;
        if ( parseSyllables ( s, syllables, linesOnly ) )
        {
            doc.lines.append ( syllables );
            continue;
        }
        QList<qint64> stamps;
        qsizetype     after = 0;
        auto          it    = lrc.globalMatch ( s );
        while ( it.hasNext () )
        {
            auto token = it.next ();
            if ( !QStringView ( s ).mid ( after, token.capturedStart () - after ).trimmed ().isEmpty () )
                break;
            qint64 start = timeOf ( token.capturedView ( 1 ) );
            if ( start >= 0 )
                stamps.append ( start );
            if ( stamps.size () > 256 )
                return false;
            after = token.capturedEnd ();
        }
        if ( !stamps.isEmpty () )
        {
            const QString body = s.mid ( after ).trimmed ();
            Line          line;
            line.start = stamps.first ();
            parseTags ( line, body );
            for ( const auto start : stamps )
            {
                auto         copy = line;
                const qint64 diff = start - line.start;
                copy.start        = start;
                if ( copy.end > 0 )
                    copy.end += diff;
                if ( diff != 0 )
                    for ( auto& word : copy.words )
                    {
                        word.start += diff;
                        word.end += diff;
                    }
                doc.lines.append ( copy );
            }
        }
        else if ( !s.startsWith ( '[' ) && !s.startsWith ( '{' ) && s != "WEBVTT" )
        {
            plain.append ( s );
        }
    }
    doc.timed = !doc.lines.isEmpty ();
    if ( !doc.timed )
    {
        for ( auto& s : plain )
        {
            Line line;
            line.text = s;
            doc.lines.append ( line );
        }
    }
    return !doc.lines.isEmpty ();
}

void normalize ( Document& doc )
{
    if ( !doc.timed )
        return;
    std::stable_sort (
        doc.lines.begin (),
        doc.lines.end (),
        [] ( const Line& a, const Line& b )
        {
            return a.start < b.start;
        }
    );
    QList<Line> clean;
    for ( auto& line : doc.lines )
    {
        if ( line.start < 0 || line.start > maxTime )
            continue;
        if ( !clean.isEmpty () && line.start == clean.last ().start && !line.harmony && !line.right
             && line.words.isEmpty () && !line.text.isEmpty () )
        {
            Line& prev = clean.last ();
            if ( prev.text.isEmpty () )
                prev = line;
            else if ( prev.text != line.text && prev.translation.isEmpty () )
                prev.translation = line.text;
            else if ( prev.text != line.text && prev.translation != line.text )
                prev.phonetic = line.text;
            continue;
        }
        clean.append ( std::move ( line ) );
    }
    doc.lines      = std::move ( clean );
    qsizetype next = 0;
    for ( qsizetype i = 0; i < doc.lines.size (); ++i )
    {
        auto& line = doc.lines[ i ];
        while ( next < doc.lines.size () && doc.lines.at ( next ).start == line.start )
            ++next;
        qint64 fallback = next < doc.lines.size () ? doc.lines.at ( next ).start
                        : doc.length > line.start  ? doc.length
                                                   : line.start + 5000;
        if ( line.end <= line.start )
            line.end = fallback;
        if ( !line.words.isEmpty () )
        {
            auto& last = line.words.last ();
            if ( last.end <= last.start )
                last.end = qMax ( last.start + 1, line.end );
            line.end = qMax ( line.end, last.end );
        }
        doc.length = qMax ( doc.length, line.end );
    }
}
} // anonymous namespace

double Line::progress ( qint64 position ) const
{
    if ( words.isEmpty () )
        return position >= start ? text.size () : 0.0;
    const auto i = std::upper_bound (
        words.cbegin (),
        words.cend (),
        position,
        [] ( qint64 t, const Word& w )
        {
            return t < w.start;
        }
    );
    if ( i == words.cbegin () )
        return 0;
    const Word& word = *std::prev ( i );
    if ( i == words.cend () && position >= word.end )
        return text.size ();
    return word.from + word.count * lyric_fraction ( position, word.start, word.end );
}

bool Document::hasWords () const
{
    return std::any_of (
        lines.cbegin (),
        lines.cend (),
        [] ( const Line& line )
        {
            return !line.words.isEmpty ();
        }
    );
}

bool Document::hasTranslation () const
{
    return std::any_of (
        lines.cbegin (),
        lines.cend (),
        [] ( const Line& line )
        {
            return !line.translation.isEmpty ();
        }
    );
}

bool Document::hasPhonetic () const
{
    return std::any_of (
        lines.cbegin (),
        lines.cend (),
        [] ( const Line& line )
        {
            return !line.phonetic.isEmpty ();
        }
    );
}

int Document::indexAt ( qint64 position ) const
{
    if ( !timed || lines.isEmpty () )
        return -1;
    auto it = std::upper_bound (
        lines.cbegin (),
        lines.cend (),
        position,
        [] ( qint64 t, const Line& line )
        {
            return t < line.start;
        }
    );
    auto index = int ( it - lines.cbegin () ) - 1;
    while ( index > 0 && lines[ index ].harmony && lines[ index - 1 ].active ( position ) )
        --index;
    return index;
}

int Document::attach ( const Document& other, bool phonetic )
{
    int changed = 0;
    for ( int i = 0; i < other.lines.size (); ++i )
    {
        const auto& src = other.lines[ i ];
        if ( src.text.isEmpty () )
            continue;
        int target = i;
        if ( other.timed && timed )
        {
            const qint64 pos = src.start - other.offset + offset;
            target           = indexAt ( pos );
            if ( target + 1 < lines.size ()
                 && ( target < 0
                      || std::abs ( lines[ target + 1 ].start - pos ) < std::abs ( lines[ target ].start - pos ) ) )
                ++target;
            if ( target < 0 || std::abs ( lines[ target ].start - pos ) > 600 )
                continue;
        }
        if ( target >= lines.size () )
            break;
        ( phonetic ? lines[ target ].phonetic : lines[ target ].translation ) = src.text;
        ++changed;
    }
    return changed;
}

Document Document::parse ( QString text, QString* error )
{
    Document doc;
    if ( error )
        error->clear ();
    if ( text.size () > maxBytes || text.contains ( QChar::Null ) )
    {
        if ( error )
            *error = QStringLiteral ( "歌词过大或含有二进制数据。" );
        return {};
    }
    if ( text.startsWith ( QChar::ByteOrderMark ) )
        text.remove ( 0, 1 );
    doc.raw         = text.replace ( "\r\n", "\n" ).replace ( '\r', '\n' );
    const auto view = QStringView ( doc.raw ).trimmed ();
    const bool xml  = view.startsWith ( u"<?xml" ) || view.startsWith ( u"<tt" ) || view.startsWith ( u"<tt:" );
    bool       ok   = xml ? parseTtml ( doc ) : parseText ( doc );
    if ( xml )
        doc.timed = true;
    if ( ok && doc.lines.size () <= maxLines )
    {
        normalize ( doc );
        if ( !doc.lines.isEmpty () )
            return doc;
    }
    if ( error )
        *error = QStringLiteral ( "未读到有效的歌词，请检查时间标记或文本格式。" );
    return {};
}

Document Document::read ( const QString& path, QString* error )
{
    QFile f ( path );
    if ( !f.open ( QIODevice::ReadOnly ) )
    {
        if ( error )
            *error = f.errorString ();
        return {};
    }
    if ( f.size () > maxBytes )
    {
        if ( error )
            *error = QStringLiteral ( "歌词文件超过 4 MiB。" );
        return {};
    }
    return parse ( decode ( f.read ( maxBytes + 1 ) ), error );
}

QString stamp ( qint64 ms, bool srt )
{
    ms           = qMax<qint64> ( 0, ms );
    const auto n = [] ( qint64 i, int width = 2 )
    {
        return QString::number ( i ).rightJustified ( width, '0' );
    };
    QString s = srt ? n ( ms / 3600000 ) + ":" + n ( ms / 60000 % 60 ) : n ( ms / 60000 );
    return s + ":" + n ( ms / 1000 % 60 ) + ( srt ? "," : "." ) + n ( ms % 1000, 3 );
}

QString clockText ( qint64 ms )
{
    if ( ms < 0 )
        return QStringLiteral ( "–:––" );
    return ms >= 3600000 ? stamp ( ms, true ).left ( 8 ) : stamp ( ms ).left ( 5 );
}

QString Document::serialize ( Format fmt, qint64 shift, bool includeTranslation ) const
{
    QString result;
    auto    add = [ & ] ( const QString& s )
    {
        result += s;
        result += '\n';
    };
    const bool meta = fmt != Format::Text && fmt != Format::Srt;
    if ( meta )
    {
        if ( !title.isEmpty () )
            add ( "[ti:" + title + "]" );
        if ( !artist.isEmpty () )
            add ( "[ar:" + artist + "]" );
        if ( !album.isEmpty () )
            add ( "[al:" + album + "]" );
    }
    int        number = 0;
    const auto change = [ =, this ] ( qint64 t )
    {
        return qMax<qint64> ( 0, t - offset + shift );
    };
    for ( const auto& line : lines )
    {
        if ( fmt == Format::Srt && !line.text.isEmpty () )
        {
            add ( QString::number ( ++number ) );
            add (
                stamp ( change ( line.start ), true ) + " --> "
                + stamp ( qMax ( change ( line.start ) + 1, change ( line.end ) ), true )
            );
            add ( line.text );
            if ( includeTranslation && !line.translation.isEmpty () )
                add ( line.translation );
            add ( {} );
            continue;
        }
        if ( !meta )
        {
            if ( fmt == Format::Text )
            {
                add ( line.text );
                if ( includeTranslation && !line.translation.isEmpty () )
                    add ( line.translation );
            }
            continue;
        }
        const QString prefix = "[" + stamp ( change ( line.start ) ) + "]";
        QString       s      = prefix;
        if ( fmt == Format::Syllable && !line.text.isEmpty () )
        {
            s = "[" + QString::number ( ( line.harmony ? 6 : 3 ) + ( line.right ? 2 : 1 ) ) + "]";
            if ( line.words.isEmpty () )
                s += line.text + QString ( "(%1,%2)" ).arg ( change ( line.start ) ).arg ( line.end - line.start );
            else
            {
                for ( qsizetype i = 0; i < line.words.size (); ++i )
                {
                    const auto& word = line.words[ i ];
                    const auto  from = i ? word.from : 0;
                    const auto  to   = i + 1 < line.words.size () ? line.words[ i + 1 ].from : line.text.size ();
                    s += line.text.mid ( from, to - from )
                       + QString ( "(%1,%2)" ).arg ( change ( word.start ) ).arg ( word.end - word.start );
                }
            }
        }
        else if ( fmt == Format::EnhancedLrc && !line.words.isEmpty () )
        {
            for ( qsizetype i = 0; i < line.words.size (); ++i )
            {
                const auto& word = line.words[ i ];
                const auto  from = i ? word.from : 0;
                const auto  to   = i + 1 < line.words.size () ? line.words[ i + 1 ].from : line.text.size ();
                s += "<" + stamp ( change ( word.start ) ) + ">" + line.text.mid ( from, to - from );
                const auto next = i + 1 < line.words.size () ? line.words[ i + 1 ].start : line.end;
                if ( word.end < next )
                    s += "<" + stamp ( change ( word.end ) ) + ">";
            }
            s += "<" + stamp ( change ( line.end ) ) + ">";
        }
        else
            s += line.text;
        add ( s );
        if ( includeTranslation && !line.translation.isEmpty () )
            add ( prefix + QString ( line.translation ).replace ( '\n', ' ' ) );
        if ( includeTranslation && !line.phonetic.isEmpty () )
            add ( prefix + line.phonetic );
    }
    return result;
}

QStringList lyricExtensions ()
{
    return { "lys", "ttml", "yrc", "qrc", "elrc", "lrc", "ll", "srt", "vtt", "txt" };
}

QStringList trackKeys ( const QString& artist, const QString& title )
{
    QStringList keys;
    if ( !artist.trimmed ().isEmpty () )
        keys << artist + " - " + title << title + " - " + artist;
    keys << title;
    static const QRegularExpression reserved ( R"([<>:"/\\|?*])" );
    for ( auto& key : keys )
        key = key.trimmed ().replace ( reserved, "_" );
    keys.removeAll ( {} );
    keys.removeDuplicates ();
    return keys;
}

QString findSidecar ( const QStringList& directories, const QStringList& songNames, const QStringList& suffixes )
{
    const auto extensions = suffixes.isEmpty () ? lyricExtensions () : suffixes;
    for ( const auto& path : directories )
    {
        if ( path.isEmpty () )
            continue;
        const QDir dir ( path );
        for ( const QString& song : songNames )
        {
            if ( song.isEmpty () || song.contains ( '/' ) || song.contains ( '\\' ) )
                continue;
            for ( const auto& suffix : extensions )
            {
                const auto file = dir.absoluteFilePath ( song + "." + suffix );
                if ( QFileInfo ( file ).isFile () )
                    return file;
            }
        }
    }
    return {};
}
} // namespace Lyrics
