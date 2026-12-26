#pragma once
#include <QDialog>
#include <playlistwriter.h>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QStackedWidget;
namespace Lyrics {
class PlaylistDialog final : public QDialog {
public:
    using QDialog::QDialog;
    void setup(PlaylistWriter &session,const SpotifyItem &song);
    void reject() override;
private:
    PlaylistWriter *writer=nullptr;
    SpotifyItem item;
    QLabel *heading,*feedback,*empty;
    QStackedWidget *pages;
    QLineEdit *search,*name,*description;
    QListWidget *targets;
    QPushButton *switchPage,*load,*publish,*submit,*closeButton;
    bool creating() const;
    QString selected() const;
    void present(bool create);
    void filter();
    void render();
    void updateActions(bool showMessage=false);
    void confirm();
};
} // namespace Lyrics
