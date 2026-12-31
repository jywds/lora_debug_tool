#include "mainwindow.h"
#include "./ui_mainwindow.h"

#include <QDateTime>
#include <QFontDatabase>
#include <QMessageBox>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSerialPortInfo>
#include <QShortcut>
#include <QTextCursor>

// ===== 构造 / 析构 =====

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_serial(new QSerialPort(this))
{
    ui->setupUi(this);

    initParamCombos();
    initDefaultParams();

    // 收发区使用等宽字体，便于对齐 ASCII / HEX 数据
    const QFont monoFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    ui->recvEdit->setFont(monoFont);
    ui->sendEdit->setFont(monoFont);
    ui->recvEdit->setMaximumBlockCount(5000);   // 限制行数，长时间接收不占满内存

    connect(ui->refreshPortButton, &QPushButton::clicked, this, &MainWindow::refreshPorts);
    connect(ui->openButton, &QPushButton::clicked, this, &MainWindow::togglePort);
    connect(ui->sendButton, &QPushButton::clicked, this, &MainWindow::sendData);
    connect(ui->clearRecvButton, &QPushButton::clicked, this, &MainWindow::clearReceive);
    connect(ui->clearSendButton, &QPushButton::clicked, this, &MainWindow::clearSend);

    connect(m_serial, &QSerialPort::readyRead, this, &MainWindow::handleReadyRead);
    connect(m_serial, &QSerialPort::errorOccurred, this, &MainWindow::handleSerialError);

    // Ctrl+Enter 快捷发送
    auto *sendShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Return")), ui->sendEdit);
    connect(sendShortcut, &QShortcut::activated, this, &MainWindow::sendData);

    refreshPorts();
    updateUiState();
    updateCounters();
    statusBar()->showMessage(tr("就绪：选择端口和波特率后，点击“打开串口”"));
}

MainWindow::~MainWindow()
{
    if (m_serial->isOpen())
        m_serial->close();
    delete ui;
}

// ===== 初始化 =====

void MainWindow::initParamCombos()
{
    // 波特率：可编辑下拉框，常用值列表，也允许手填
    ui->baudComboBox->setEditable(true);
    const QList<qint32> baudRates = {1200, 2400, 4800, 9600, 19200, 38400,
                                     57600, 115200, 230400, 460800, 921600};
    for (qint32 rate : baudRates)
        ui->baudComboBox->addItem(QString::number(rate), rate);

    ui->dataBitsComboBox->addItem(QStringLiteral("5"), QSerialPort::Data5);
    ui->dataBitsComboBox->addItem(QStringLiteral("6"), QSerialPort::Data6);
    ui->dataBitsComboBox->addItem(QStringLiteral("7"), QSerialPort::Data7);
    ui->dataBitsComboBox->addItem(QStringLiteral("8"), QSerialPort::Data8);

    ui->parityComboBox->addItem(tr("无校验"), QSerialPort::NoParity);
    ui->parityComboBox->addItem(tr("偶校验"), QSerialPort::EvenParity);
    ui->parityComboBox->addItem(tr("奇校验"), QSerialPort::OddParity);
    ui->parityComboBox->addItem(tr("标记"), QSerialPort::MarkParity);
    ui->parityComboBox->addItem(tr("空格"), QSerialPort::SpaceParity);

    ui->stopBitsComboBox->addItem(QStringLiteral("1"), QSerialPort::OneStop);
    ui->stopBitsComboBox->addItem(QStringLiteral("1.5"), QSerialPort::OneAndHalfStop);
    ui->stopBitsComboBox->addItem(QStringLiteral("2"), QSerialPort::TwoStop);

    ui->flowControlComboBox->addItem(tr("无"), QSerialPort::NoFlowControl);
    ui->flowControlComboBox->addItem(tr("硬件 RTS/CTS"), QSerialPort::HardwareControl);
    ui->flowControlComboBox->addItem(tr("软件 XON/XOFF"), QSerialPort::SoftwareControl);

    // 发送结尾字符
    ui->newlineComboBox->addItem(tr("无"), QString());
    ui->newlineComboBox->addItem(tr("CRLF  \\r\\n"), QStringLiteral("\r\n"));
    ui->newlineComboBox->addItem(tr("LF  \\n"), QStringLiteral("\n"));
    ui->newlineComboBox->addItem(tr("CR  \\r"), QStringLiteral("\r"));
}

void MainWindow::initDefaultParams()
{
    // LoRa 模块（E32/E22 一类透传/AT 固件）默认多为 9600 8N1，无流控
    int idx = ui->baudComboBox->findData(9600);
    if (idx >= 0)
        ui->baudComboBox->setCurrentIndex(idx);

    idx = ui->dataBitsComboBox->findData(QSerialPort::Data8);
    if (idx >= 0)
        ui->dataBitsComboBox->setCurrentIndex(idx);

    idx = ui->parityComboBox->findData(QSerialPort::NoParity);
    if (idx >= 0)
        ui->parityComboBox->setCurrentIndex(idx);

    idx = ui->stopBitsComboBox->findData(QSerialPort::OneStop);
    if (idx >= 0)
        ui->stopBitsComboBox->setCurrentIndex(idx);

    idx = ui->flowControlComboBox->findData(QSerialPort::NoFlowControl);
    if (idx >= 0)
        ui->flowControlComboBox->setCurrentIndex(idx);

    ui->newlineComboBox->setCurrentIndex(0);   // 默认不追加结尾字符
}

// ===== 端口枚举 =====

void MainWindow::refreshPorts()
{
    const QString previousPort = ui->portComboBox->currentData().toString();

    ui->portComboBox->clear();
    const auto ports = QSerialPortInfo::availablePorts();
    for (const QSerialPortInfo &info : ports) {
        QString label = info.portName();
        if (!info.description().isEmpty())
            label += QStringLiteral("  %1").arg(info.description());
        ui->portComboBox->addItem(label, info.portName());
    }

    if (ui->portComboBox->count() == 0) {
        ui->portComboBox->addItem(tr("未检测到串口"), QString());
    } else if (!previousPort.isEmpty()) {
        const int idx = ui->portComboBox->findData(previousPort);
        if (idx >= 0)
            ui->portComboBox->setCurrentIndex(idx);
    }
}

// ===== 打开 / 关闭 =====

void MainWindow::togglePort()
{
    if (m_serial->isOpen())
        closePort();
    else
        openPort();
}

void MainWindow::openPort()
{
    const QString portName = ui->portComboBox->currentData().toString();
    if (portName.isEmpty()) {
        QMessageBox::warning(this, tr("打开串口"),
                             tr("没有可用串口，请检查 USB 转串口设备后点击“刷新”。"));
        return;
    }

    const int baudRate = ui->baudComboBox->currentText().toInt();
    if (baudRate <= 0) {
        QMessageBox::warning(this, tr("打开串口"), tr("波特率无效，请输入正整数。"));
        return;
    }

    m_serial->setPortName(portName);
    m_serial->setBaudRate(baudRate);
    m_serial->setDataBits(
        static_cast<QSerialPort::DataBits>(ui->dataBitsComboBox->currentData().toInt()));
    m_serial->setParity(
        static_cast<QSerialPort::Parity>(ui->parityComboBox->currentData().toInt()));
    m_serial->setStopBits(
        static_cast<QSerialPort::StopBits>(ui->stopBitsComboBox->currentData().toInt()));
    m_serial->setFlowControl(
        static_cast<QSerialPort::FlowControl>(ui->flowControlComboBox->currentData().toInt()));

    if (!m_serial->open(QIODevice::ReadWrite)) {
        QMessageBox::critical(this, tr("打开串口失败"),
                              tr("无法打开 %1：%2").arg(portName, m_serial->errorString()));
        return;
    }

    m_serial->clearError();
    updateUiState();
    statusBar()->showMessage(tr("已打开 %1  %2").arg(portName, frameDescription()));
}

void MainWindow::closePort()
{
    if (!m_serial->isOpen())
        return;

    m_serial->close();
    updateUiState();
    statusBar()->showMessage(tr("串口已关闭"));
}

// ===== 接收 =====

void MainWindow::handleReadyRead()
{
    const QByteArray data = m_serial->readAll();
    if (data.isEmpty())
        return;

    m_rxBytes += data.size();
    appendReceive(data);
    updateCounters();
}

void MainWindow::appendReceive(const QByteArray &data)
{
    const QString text = ui->checkBoxHexRecv->isChecked()
                             ? QString::fromLatin1(data.toHex(' ').toUpper())
                             : QString::fromUtf8(data);

    ui->recvEdit->moveCursor(QTextCursor::End);

    if (ui->checkBoxTimestamp->isChecked()) {
        if (!ui->recvEdit->document()->isEmpty())
            ui->recvEdit->insertPlainText(QStringLiteral("\n"));
        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
        ui->recvEdit->insertPlainText(QStringLiteral("[%1] ").arg(stamp));
    }

    ui->recvEdit->insertPlainText(text);

    if (ui->checkBoxAutoScroll->isChecked()) {
        QScrollBar *bar = ui->recvEdit->verticalScrollBar();
        bar->setValue(bar->maximum());
    }
}

void MainWindow::clearReceive()
{
    ui->recvEdit->clear();
    m_rxBytes = 0;
    updateCounters();
}

// ===== 发送 =====

void MainWindow::sendData()
{
    if (!m_serial->isOpen()) {
        QMessageBox::information(this, tr("发送"), tr("串口未打开，请先打开串口。"));
        return;
    }

    const QString text = ui->sendEdit->toPlainText();
    QByteArray payload;

    if (ui->checkBoxHexSend->isChecked()) {
        bool ok = false;
        payload = parseHexString(text, &ok);
        if (!ok) {
            QMessageBox::warning(this, tr("HEX 格式错误"),
                                 tr("请按 16 进制输入，例如：01 03 00 00 00 0A"));
            return;
        }
    } else {
        payload = text.toUtf8();
    }

    payload += lineEnding();

    if (payload.isEmpty())
        return;

    const qint64 written = m_serial->write(payload);
    if (written < 0) {
        QMessageBox::warning(this, tr("发送失败"), m_serial->errorString());
        return;
    }

    m_txBytes += written;
    updateCounters();
    statusBar()->showMessage(tr("已发送 %1 字节").arg(written), 2000);
}

void MainWindow::clearSend()
{
    ui->sendEdit->clear();
}

// ===== 工具函数 =====

QByteArray MainWindow::lineEnding() const
{
    return ui->newlineComboBox->currentData().toString().toLatin1();
}

QByteArray MainWindow::parseHexString(const QString &text, bool *ok)
{
    *ok = false;

    QString cleaned = text;
    cleaned.remove(QRegularExpression(QStringLiteral("[\\s,;:]")));
    cleaned.remove(QStringLiteral("0x"), Qt::CaseInsensitive);
    cleaned.remove(QStringLiteral("\\x"), Qt::CaseInsensitive);

    if (cleaned.isEmpty())
        return {};

    static const QRegularExpression hexOnly(QStringLiteral("^[0-9A-Fa-f]+$"));
    if (!hexOnly.match(cleaned).hasMatch())
        return {};
    if (cleaned.size() % 2 != 0)
        return {};

    *ok = true;
    return QByteArray::fromHex(cleaned.toLatin1());
}

QString MainWindow::frameDescription() const
{
    // 形如 9600 8N1，与常见串口工具显示习惯一致
    QChar parityChar = QLatin1Char('N');
    switch (ui->parityComboBox->currentData().toInt()) {
    case QSerialPort::EvenParity:  parityChar = QLatin1Char('E'); break;
    case QSerialPort::OddParity:   parityChar = QLatin1Char('O'); break;
    case QSerialPort::MarkParity:  parityChar = QLatin1Char('M'); break;
    case QSerialPort::SpaceParity: parityChar = QLatin1Char('S'); break;
    default: break;
    }

    return QStringLiteral("%1 %2%3%4")
        .arg(ui->baudComboBox->currentText())
        .arg(ui->dataBitsComboBox->currentText())
        .arg(parityChar)
        .arg(ui->stopBitsComboBox->currentText());
}

// ===== 状态刷新 =====

void MainWindow::updateUiState()
{
    const bool open = m_serial->isOpen();

    ui->openButton->setText(open ? tr("关闭串口") : tr("打开串口"));
    ui->portComboBox->setEnabled(!open);
    ui->refreshPortButton->setEnabled(!open);
    ui->baudComboBox->setEnabled(!open);
    ui->dataBitsComboBox->setEnabled(!open);
    ui->parityComboBox->setEnabled(!open);
    ui->stopBitsComboBox->setEnabled(!open);
    ui->flowControlComboBox->setEnabled(!open);

    ui->sendButton->setEnabled(open);
}

void MainWindow::updateCounters()
{
    ui->recvCountLabel->setText(tr("RX %1 B").arg(m_rxBytes));
    ui->sendCountLabel->setText(tr("TX %1 B").arg(m_txBytes));
}

// ===== 错误处理 =====

void MainWindow::handleSerialError(QSerialPort::SerialPortError error)
{
    if (error == QSerialPort::NoError)
        return;

    const QString message = m_serial->errorString();

    // 打开失败等场景已在 openPort() 中弹窗，这里只更新状态栏
    if (!m_serial->isOpen()) {
        statusBar()->showMessage(tr("串口错误：%1").arg(message), 5000);
        return;
    }

    if (error == QSerialPort::ResourceError) {
        closePort();
        QMessageBox::critical(this, tr("串口异常"),
                              tr("串口连接已断开：%1").arg(message));
        return;
    }

    statusBar()->showMessage(tr("串口错误：%1").arg(message), 5000);
}
