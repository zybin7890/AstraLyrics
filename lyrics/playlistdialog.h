#pragma once
#include <playlistwriter.h>
#include <QDialog>

class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QListWidget;
class QPushButton;
class QStackedWidget;
namespace Lyrics
{
class PlaylistDialog final : public QDialog
{
public:
    using QDialog::QDialog;
    void setup ( PlaylistWriter& session, const SpotifyItem& song );
    void reject () override;

private:
    PlaylistWriter* writer = nullptr;
    SpotifyItem     item;
    QLabel *        heading, *feedback, *empty;
    QStackedWidget* pages;
    QLineEdit *     search, *name, *description;
    QListWidget*    targets;
    QPushButton *   switchPage, *load, *publish, *submit, *closeButton;
    bool            creating () const;
    QString         selected () const;
    void            present ( bool create );
    void            filter ();
    void            render ();
    void            updateActions ( bool showMessage = false );
    void            confirm ();
};

class PlaylistEditor final : public QDialog
{
public:
    using QDialog::QDialog;
    void setup (
        PlaylistWriter&            session,
        const SpotifyItem&         playlist,
        const SpotifyItem&         song      = {},
        int                        step      = 0,
        PlaylistWriter::ItemAction operation = PlaylistWriter::ItemAction::Move
    );
    void reject () override;
    int  destination () const;

private:
    PlaylistWriter*            writer = nullptr;
    SpotifyItem                list, item;
    PlaylistWriter::ItemAction operation;
    int                        step   = 0;
    bool                       filled = false;
    QWidget*                   form;
    QLabel *                   subject, *feedback, *counter = nullptr, *origin = nullptr;
    QString                    originalDescription;
    QLineEdit *                name = nullptr, *position = nullptr;
    QPlainTextEdit*            description = nullptr;
    QPushButton *              secret = nullptr, *publish = nullptr, *submit, *cancel;
    void                       render ();
    void                       updateActions ();
    void                       confirm ();
};
} // namespace Lyrics
