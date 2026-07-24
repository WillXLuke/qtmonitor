#include "aboutdialog.h"
#include "translationmanager.h"
#include <QVBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QApplication>

AboutDialog::AboutDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QT_TR("AboutTitle"));
    QVBoxLayout *layout = new QVBoxLayout(this);
    QLabel *title = new QLabel("<h2>" + QT_TR("AppTitle") + "</h2>", this);
    QLabel *ver = new QLabel(QString("%1: %2").arg(QT_TR("Version"), QApplication::applicationVersion()), this);
    QLabel *author = new QLabel(QString("%1: WiLuke").arg(QT_TR("Author")), this);
    layout->addWidget(title);
    layout->addWidget(ver);
    layout->addWidget(author);
    QPushButton *closeBtn = new QPushButton(QT_TR("Close"), this);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    layout->addWidget(closeBtn);
}
