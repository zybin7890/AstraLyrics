#include "sources.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>

namespace Lyrics
{
namespace
{
const QStringList ids   = { "qq", "netease", "lrclib" };
const QStringList names = { QStringLiteral ( "QQ音乐" ), QStringLiteral ( "网易云" ), QStringLiteral ( "LRCLIB" ) };
QString           key ( bool automatic )
{
    return automatic ? "lyrics/autoSources" : "lyrics/manualSources";
}
} // namespace
Sources::Sources ( QWidget* parent )
    : QWidget ( parent )
{
    auto* row = new QHBoxLayout ( this );
    row->setContentsMargins ( 0, 0, 0, 0 );
    row->setSpacing ( 6 );
    for ( int rank = 0; rank < 3; ++rank )
    {
        if ( rank > 0 )
        {
            auto* arrow = new QLabel ( QStringLiteral ( "›" ), this );
            arrow->setStyleSheet ( "color:#87a598; font-size:18px;" );
            row->addWidget ( arrow );
        }
        auto* box = priorities[ rank ] = new QComboBox;
        box->setObjectName ( QString ( "priority%1" ).arg ( rank + 1 ) );
        const auto label = QStringLiteral ( "第 %1 顺位" ).arg ( rank + 1 );
        box->setAccessibleName ( label );
        box->setToolTip ( label + QStringLiteral ( "，与其他位置重复时会交换顺序" ) );
        box->setSizePolicy ( QSizePolicy::Ignored, QSizePolicy::Fixed );
        box->setMinimumWidth ( 82 );
        box->setStyleSheet (
            "QComboBox {font-size:13px; padding:8px 3px 8px 8px;} QComboBox::drop-down {width:19px;} "
            "QComboBox::down-arrow {width:12px;height:12px;}"
        );
        for ( int i = 0; i < ids.size (); ++i )
            box->addItem ( names[ i ], ids[ i ] );
        box->addItem ( QStringLiteral ( "关闭" ), QString () );
        box->setCurrentIndex ( 3 );
        row->addWidget ( box, 1 );
        connect (
            box,
            &QComboBox::currentIndexChanged,
            this,
            [ this, box, rank ]
            {
                select ( rank, box->property ( "last" ).toString () );
                emit changed ();
            }
        );
    }
}

void Sources::select ( int rank, const QString& previous )
{
    auto*      current = priorities[ rank ];
    const auto id      = current->currentData ().toString ();
    current->setProperty ( "last", id );
    if ( id.isEmpty () )
        return;
    for ( auto* other : priorities )
    {
        if ( other == current || other->currentData ().toString () != id )
            continue;
        QSignalBlocker guard ( other );
        other->setCurrentIndex ( other->findData ( previous ) );
        other->setProperty ( "last", previous );
    }
}

void Sources::setOrder ( const QStringList& providers )
{
    for ( int rank = 0; rank < 3; ++rank )
    {
        auto*          box = priorities[ rank ];
        QSignalBlocker guard ( box );
        const int      id = ids.indexOf ( providers.value ( rank ) );
        box->setCurrentIndex ( id < 0 ? 3 : id );
        box->setProperty ( "last", box->currentData () );
    }
}

QStringList Sources::order () const
{
    QStringList result;
    for ( auto* b : priorities )
    {
        const auto id = b->currentData ().toString ();
        if ( !id.isEmpty () && !result.contains ( id ) )
            result << id;
    }
    return result;
}

QString Sources::description () const
{
    QStringList result;
    for ( const auto& id : order () )
        result << names.value ( ids.indexOf ( id ) );
    return result.join ( QStringLiteral ( "、" ) );
}

QStringList Sources::read ( QSettings& prefs, bool automatic )
{
    if ( !prefs.contains ( key ( automatic ) ) )
    {
        // An existing LRCLIB-only opt-in must not add new services without consent.
        if ( automatic && prefs.value ( "lyrics/online", false ).toBool () )
            return { "lrclib" };
        return ids;
    }
    QStringList result;
    for ( const auto& id : prefs.value ( key ( automatic ) ).toString ().split ( ',' ) )
        if ( ids.contains ( id ) && !result.contains ( id ) )
            result << id;
    return result;
}

void Sources::save ( QSettings& prefs, bool automatic ) const
{
    prefs.setValue ( key ( automatic ), order ().join ( ',' ) );
}
} // namespace Lyrics
