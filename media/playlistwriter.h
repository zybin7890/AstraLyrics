#pragma once
#include "spotifyclient.h"

#include <functional>
#include <QJsonObject>

// One short-lived transaction per dialog. Reads use the normal connection,
// writes carry a visibility-specific grant, independent of playback.
class PlaylistWriter final : public QObject
{
    Q_OBJECT
public:
    struct Target
    {
        SpotifyItem playlist;
        bool        published = false, shared = false;
        int         count = -1;
        QString     description, snapshot;
    };
    using Reply    = std::function<void ( const QJsonObject&, const QString&, bool uncertain )>;
    using Approval = std::function<void ( const QString& )>;
    struct Backend
    {
        std::function<
            void ( const QByteArray& method, const QString& path, const QJsonObject& body, const QString& scope, Reply )
        >
                                                                                       request;
        std::function<void ( const QString& scope, const QString& account, Approval )> authorize;
        std::function<bool ( const QString& scope, const QString& account )>           granted;
    };
    enum class State
    {
        Ready,
        Loading,
        Checking,
        Authorizing,
        Sending,
        Failed,
        Blocked,
        Uncertain,
        Duplicate,
        Done
    };
    enum class ItemAction
    {
        Move,
        Remove
    };
    explicit PlaylistWriter ( Backend backend, QObject* parent = nullptr );
    State state () const
    {
        return stage;
    }
    bool busy () const;
    bool editable () const;
    bool needsGrant ( bool published ) const;
    bool hasMore () const
    {
        return next >= 0;
    }
    const QString& message () const
    {
        return feedback;
    }
    const QList<Target>& targets () const
    {
        return choices;
    }
    const Target& destination () const
    {
        return target;
    }
    bool created () const
    {
        return made;
    }
    void loadMore ();
    void create ( const QString& name, const QString& description, bool published, const QString& item = {} );
    void add ( const QString& playlist, const QString& item );
    void manage ( const QString& playlist, const SpotifyItem& selection = {}, ItemAction action = ItemAction::Move );
    void revise ( const QString& name, const QString& description, bool published );
    void moveItem ( int destination ); // Absolute zero-based position after the move.
    void removeItem ();
signals:
    void changed ();
    void written ( const SpotifyItem& playlist, bool created );

private:
    Backend        backend;
    QList<Target>  choices;
    Target         target;
    State          stage = State::Ready;
    QString        feedback, owner, account, track;
    int            next     = 0;
    int            source   = -1;
    bool           made     = false;
    bool           removing = false;
    static QString permission ( bool published );
    void           change ( State value, const QString& message = {} );
    void           identify ( std::function<void ()> then );
    void           get ( const QString& path, std::function<void ( const QJsonObject& )> done );
    void           inspect ( int offset );
    void           checkRemoval ( const Target& list, int offset );
    void           authorize ( std::function<void ()> send );
    void           submit ( const QJsonObject& details = {} );
    void           readTarget ( const QString& uri, std::function<void ( const Target& )> done );
    void           commit ( QJsonObject changes );
};
