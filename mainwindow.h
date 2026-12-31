#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QSerialPort>

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

private slots:
    void refreshPorts();
    void togglePort();
    void handleReadyRead();
    void handleSerialError(QSerialPort::SerialPortError error);
    void sendData();
    void clearReceive();
    void clearSend();

private:
    void initParamCombos();
    void initDefaultParams();
    void updateUiState();
    void updateCounters();
    void appendReceive(const QByteArray &data);
    void openPort();
    void closePort();
    QByteArray lineEnding() const;
    QString frameDescription() const;
    static QByteArray parseHexString(const QString &text, bool *ok);

    Ui::MainWindow *ui;
    QSerialPort *m_serial = nullptr;
    qint64 m_rxBytes = 0;
    qint64 m_txBytes = 0;
};

#endif // MAINWINDOW_H
