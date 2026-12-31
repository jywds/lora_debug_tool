#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QSerialPort>
#include <functional>

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class QTimer;
class QWidget;
class QGridLayout;
class QComboBox;
class QSpinBox;
class QLineEdit;
class QDockWidget;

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
    void enterAtMode();
    void onAtEnterTimeout();

private:
    enum AtEnterState {
        AtIdle,
        WaitAckCode,
        WaitEnterOk
    };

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

    // AT 指令面板
    void createAtDock();
    QWidget *buildAtPanel();
    void bindAtRow(QGridLayout *grid, int row, const QString &title, const QString &cmd,
                   QWidget *editor, bool queryable,
                   std::function<QString()> valueGetter, const QString &tip);
    void sendAtCommand(const QString &cmd);
    void sendRawBytes(const QByteArray &data, const QString &hint);
    void processAtEnterHandshake(const QByteArray &data);

    Ui::MainWindow *ui;
    QSerialPort *m_serial = nullptr;
    qint64 m_rxBytes = 0;
    qint64 m_txBytes = 0;

    QDockWidget *m_atDock = nullptr;
    QTimer *m_atEnterTimer = nullptr;
    AtEnterState m_atEnterState = AtIdle;
};

#endif // MAINWINDOW_H
