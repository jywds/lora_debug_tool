#include "mainwindow.h"
#include "./ui_mainwindow.h"

#include <QComboBox>
#include <QDateTime>
#include <QDockWidget>
#include <QFontDatabase>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QAction>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QSerialPortInfo>
#include <QShortcut>
#include <QSpinBox>
#include <QTextCursor>
#include <QTimer>
#include <QVBoxLayout>

// ===== 构造 / 析构 =====

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_serial(new QSerialPort(this))
{
    ui->setupUi(this);

    initParamCombos();
    initDefaultParams();
    createAtDock();

    m_atEnterTimer = new QTimer(this);
    m_atEnterTimer->setSingleShot(true);
    connect(m_atEnterTimer, &QTimer::timeout, this, &MainWindow::onAtEnterTimeout);

    // 等宽字体，便于对齐 ASCII / HEX 数据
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
    // LoRa 模块（WH-L101 默认 115200 8N1）
    int idx = ui->baudComboBox->findData(115200);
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

    m_atEnterState = AtIdle;
    if (m_atEnterTimer)
        m_atEnterTimer->stop();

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

    processAtEnterHandshake(data);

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
    // 形如 115200 8N1，与常见串口工具显示习惯一致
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

// =====================================================================
// AT 指令面板（WH-L101-L-P）
// =====================================================================

void MainWindow::sendRawBytes(const QByteArray &data, const QString &hint)
{
    if (!m_serial->isOpen()) {
        QMessageBox::information(this, tr("AT 指令"), tr("串口未打开，请先打开串口。"));
        return;
    }
    m_serial->write(data);
    if (!hint.isEmpty())
        statusBar()->showMessage(hint, 3000);
}

void MainWindow::sendAtCommand(const QString &cmd)
{
    // 手册要求 AT 指令以 CR/LF/CRLF 结尾，这里统一用 CRLF
    sendRawBytes(cmd.toLatin1() + QByteArrayLiteral("\r\n"),
                 tr("发送：%1").arg(cmd));
}

void MainWindow::enterAtMode()
{
    if (!m_serial->isOpen()) {
        QMessageBox::information(this, tr("进入 AT 模式"), tr("串口未打开，请先打开串口。"));
        return;
    }

    // 透传 -> 命令模式：先发不带回车的 +++，收到确认码 a 后回 a
    m_atEnterState = WaitAckCode;
    m_serial->write("+++");
    m_atEnterTimer->start(3000);
    statusBar()->showMessage(tr("已发送 +++，等待模块确认码 a …"));
}

void MainWindow::processAtEnterHandshake(const QByteArray &data)
{
    if (m_atEnterState == AtIdle)
        return;

    const QString text = QString::fromLatin1(data);

    if (m_atEnterState == WaitAckCode) {
        if (text.contains(QLatin1Char('a'))) {
            m_atEnterState = WaitEnterOk;
            m_serial->write("a");   // 确认码本身不带回车
            m_atEnterTimer->start(3000);
            statusBar()->showMessage(tr("已回确认码 a，等待 +OK …"));
        }
    } else if (m_atEnterState == WaitEnterOk) {
        if (text.contains(QStringLiteral("OK"), Qt::CaseInsensitive)) {
            m_atEnterState = AtIdle;
            m_atEnterTimer->stop();
            statusBar()->showMessage(tr("已进入 AT 命令模式"), 4000);
        }
    }
}

void MainWindow::onAtEnterTimeout()
{
    if (m_atEnterState == AtIdle)
        return;

    m_atEnterState = AtIdle;
    statusBar()->showMessage(
        tr("进入 AT 模式超时：请确认模块处于透传模式、波特率正确，且 +++ 前后满足手册时序"), 6000);
}

// 生成一行：标题 | 编辑控件 | 查询 | 设置
void MainWindow::bindAtRow(QGridLayout *grid, int row, const QString &title,
                           const QString &cmd, QWidget *editor, bool queryable,
                           std::function<QString()> valueGetter, const QString &tip)
{
    auto *label = new QLabel(title);
    if (!tip.isEmpty()) {
        label->setToolTip(tip);
        editor->setToolTip(tip);
    }

    grid->addWidget(label, row, 0);
    grid->addWidget(editor, row, 1);

    if (queryable) {
        auto *queryBtn = new QPushButton(tr("查"));
        queryBtn->setFixedWidth(40);
        queryBtn->setToolTip(tr("查询 AT+%1").arg(cmd));
        connect(queryBtn, &QPushButton::clicked, this, [this, cmd] {
            sendAtCommand(QStringLiteral("AT+%1").arg(cmd));
        });
        grid->addWidget(queryBtn, row, 2);
    }

    if (valueGetter) {
        auto *setBtn = new QPushButton(tr("设"));
        setBtn->setFixedWidth(40);
        setBtn->setToolTip(tr("设置 AT+%1=…").arg(cmd));
        connect(setBtn, &QPushButton::clicked, this, [this, cmd, valueGetter] {
            const QString value = valueGetter();
            if (value.isEmpty())
                return;     // getter 内部已弹窗提示
            sendAtCommand(QStringLiteral("AT+%1=%2").arg(cmd, value));
        });
        grid->addWidget(setBtn, row, 3);
    }
}

static QComboBox *makeCombo(std::initializer_list<std::pair<QString, QVariant>> items,
                            const QVariant &current = {})
{
    auto *combo = new QComboBox;
    for (const auto &[text, data] : items)
        combo->addItem(text, data);
    if (current.isValid()) {
        const int idx = combo->findData(current);
        if (idx >= 0)
            combo->setCurrentIndex(idx);
    }
    return combo;
}

static QSpinBox *makeSpin(int min, int max, int value, const QString &suffix = {})
{
    auto *spin = new QSpinBox;
    spin->setRange(min, max);
    spin->setValue(value);
    if (!suffix.isEmpty())
        spin->setSuffix(suffix);
    return spin;
}

QWidget *MainWindow::buildAtPanel()
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    auto *container = new QWidget;
    auto *outer = new QVBoxLayout(container);
    outer->setContentsMargins(6, 6, 6, 6);
    outer->setSpacing(8);

    // ---- 进入/退出与常用命令 ----
    auto *quickBox = new QGroupBox(tr("命令模式 / 常用"));
    auto *quickGrid = new QGridLayout(quickBox);
    quickGrid->setHorizontalSpacing(6);
    quickGrid->setVerticalSpacing(6);

    auto *enterBtn = new QPushButton(tr("进入 AT 模式（+++ / a）"));
    enterBtn->setMinimumHeight(34);
    connect(enterBtn, &QPushButton::clicked, this, &MainWindow::enterAtMode);
    quickGrid->addWidget(enterBtn, 0, 0, 1, 2);

    struct QuickCmd { QString text; QString cmd; };
    const QList<QuickCmd> quickCmds = {
        {tr("退出命令模式 ENTM"),  QStringLiteral("AT+ENTM")},
        {tr("重启模块 Z"),         QStringLiteral("AT+Z")},
        {tr("保存为默认 CFGTF"),   QStringLiteral("AT+CFGTF")},
        {tr("恢复出厂 RELD"),      QStringLiteral("AT+RELD")},
        {tr("查询版本 VER"),       QStringLiteral("AT+VER")},
        {tr("查询节点 ID NID"),    QStringLiteral("AT+NID")},
        {tr("AT 回显开 E=ON"),     QStringLiteral("AT+E=ON")},
        {tr("AT 回显关 E=OFF"),    QStringLiteral("AT+E=OFF")},
    };
    int row = 1;
    for (int i = 0; i < quickCmds.size(); ++i) {
        const int r = row + i / 2;
        const int c = (i % 2) * 2;
        auto *btn = new QPushButton(quickCmds[i].text);
        connect(btn, &QPushButton::clicked, this, [this, cmd = quickCmds[i].cmd] {
            sendAtCommand(cmd);
        });
        quickGrid->addWidget(btn, r, c, 1, 2);
    }
    quickGrid->setColumnStretch(0, 1);
    quickGrid->setColumnStretch(1, 1);
    outer->addWidget(quickBox);

    // ---- 模块串口 AT+UART ----
    auto *uartBox = new QGroupBox(tr("模块串口 UART（数据位固定 8）"));
    auto *uartGrid = new QGridLayout(uartBox);
    uartGrid->setHorizontalSpacing(6);
    uartGrid->setVerticalSpacing(6);

    auto *uartBaud = makeCombo({{"1200", 1200}, {"2400", 2400}, {"4800", 4800},
                                {"9600", 9600}, {"19200", 19200}, {"38400", 38400},
                                {"57600", 57600}, {"115200", 115200}}, 115200);
    auto *uartParity = makeCombo({{"NONE", "NONE"}, {"EVEN", "EVEN"}, {"ODD", "ODD"}}, "NONE");
    auto *uartStop = makeCombo({{"1", "1"}, {"2", "2"}}, "1");
    auto *uartFlow = makeCombo({{"NFC（无流控）", "NFC"}, {"485", "485"}}, "NFC");

    uartGrid->addWidget(new QLabel(tr("波特率")), 0, 0);
    uartGrid->addWidget(uartBaud, 0, 1);
    uartGrid->addWidget(new QLabel(tr("校验")), 0, 2);
    uartGrid->addWidget(uartParity, 0, 3);
    uartGrid->addWidget(new QLabel(tr("停止位")), 1, 0);
    uartGrid->addWidget(uartStop, 1, 1);
    uartGrid->addWidget(new QLabel(tr("流控")), 1, 2);
    uartGrid->addWidget(uartFlow, 1, 3);

    auto *uartSetBtn = new QPushButton(tr("设置 AT+UART"));
    connect(uartSetBtn, &QPushButton::clicked, this, [=] {
        // AT+UART=baudrate,data_bits,stop_bit,parity,flowctrl
        sendAtCommand(QStringLiteral("AT+UART=%1,8,%2,%3,%4")
                          .arg(uartBaud->currentData().toString(),
                               uartStop->currentData().toString(),
                               uartParity->currentData().toString(),
                               uartFlow->currentData().toString()));
    });
    uartGrid->addWidget(uartSetBtn, 2, 0, 1, 4);
    outer->addWidget(uartBox);

    // ---- 射频 / 链路参数 ----
    auto *rfBox = new QGroupBox(tr("射频与链路参数"));
    auto *rfGrid = new QGridLayout(rfBox);
    rfGrid->setHorizontalSpacing(6);
    rfGrid->setVerticalSpacing(6);
    int r = 0;

    auto *wmode = makeCombo({{"TRANS 透传模式", "TRANS"}, {"FP 定点模式", "FP"}}, "TRANS");
    bindAtRow(rfGrid, r++, tr("工作模式"), "WMODE", wmode, true,
              [wmode] { return wmode->currentData().toString(); },
              tr("TRANS：透传（默认）；FP：定点发送模式"));

    auto *spd = makeCombo({}, 10);
    for (int i = 1; i <= 10; ++i)
        spd->addItem(tr("等级 %1").arg(i), i);
    spd->setCurrentIndex(9);
    bindAtRow(rfGrid, r++, tr("速率等级"), "SPD", spd, true,
              [spd] { return QString::number(spd->currentData().toInt()); },
              tr("LoRa 空中速率等级 1~10，默认 10；等级越高速率越快、距离越近"));

    auto *ch = makeSpin(0, 127, 72);
    bindAtRow(rfGrid, r++, tr("信道 CH"), "CH", ch, true,
              [ch] { return QString::number(ch->value()); },
              tr("L101-L：0~127，默认 72（对应 470MHz）；实际频率 = (398+CH) MHz"));

    auto *addr = makeSpin(0, 65535, 0);
    bindAtRow(rfGrid, r++, tr("目标地址"), "ADDR", addr, true,
              [addr] { return QString::number(addr->value()); },
              tr("0~65535，默认 0；65535 为广播地址，同信道同速率模块均可接收"));

    auto *fec = makeCombo({{"OFF 关闭", "OFF"}, {"ON 开启", "ON"}}, "OFF");
    bindAtRow(rfGrid, r++, tr("前向纠错"), "FEC", fec, true,
              [fec] { return fec->currentData().toString(); },
              tr("ON 后传输更稳定，但会降低通信速率；默认 OFF"));

    auto *pwr = makeSpin(10, 20, 20, QStringLiteral(" dBm"));
    bindAtRow(rfGrid, r++, tr("发射功率"), "PWR", pwr, true,
              [pwr] { return QString::number(pwr->value()); },
              tr("10~20 dBm，默认 20dBm；不建议使用小功率发送"));

    rfGrid->setColumnStretch(1, 1);
    outer->addWidget(rfBox);

    // ---- 低功耗参数 ----
    auto *pmBox = new QGroupBox(tr("功耗模式"));
    auto *pmGrid = new QGridLayout(pmBox);
    pmGrid->setHorizontalSpacing(6);
    pmGrid->setVerticalSpacing(6);
    r = 0;

    auto *pmode = makeCombo({{"RUN 运行（默认）", "RUN"}, {"WU 唤醒发送", "WU"},
                             {"LR 低功耗接收", "LR"}, {"LSR 低功耗收发", "LSR"}}, "RUN");
    bindAtRow(pmGrid, r++, tr("功耗模式"), "PMODE", pmode, true,
              [pmode] { return pmode->currentData().toString(); },
              tr("RUN：持续接收；WU：发送前加唤醒码；LR：周期唤醒接收；LSR：WAKE 引脚唤醒收发"));

    auto *itm = makeSpin(3, 240, 20, QStringLiteral(" s"));
    bindAtRow(pmGrid, r++, tr("空闲时间"), "ITM", itm, true,
              [itm] { return QString::number(itm->value()); },
              tr("3~240 秒，默认 20；LR/LSR 下无数据传输多久后进入休眠"));

    auto *wtm = makeCombo({}, 2000);
    for (int ms : {500, 1000, 1500, 2000, 2500, 3000, 3500, 4000})
        wtm->addItem(QString::number(ms), ms);
    wtm->setCurrentText(QStringLiteral("2000"));
    bindAtRow(pmGrid, r++, tr("唤醒参数"), "WTM", wtm, true,
              [wtm] { return wtm->currentData().toString(); },
              tr("500~4000ms，默认 2000；WU 为唤醒码时长，LR 为唤醒间隔；RUN/LSR 无效"));

    auto *rto = makeSpin(0, 15000, 500, QStringLiteral(" ms"));
    bindAtRow(pmGrid, r++, tr("接收超时"), "RTO", rto, true,
              [rto] { return QString::number(rto->value()); },
              tr("0~15000ms，默认 500；仅 LR/LSR 有效，速率较慢时应适当加大；LSR 设 0 时发完不开启接收"));

    auto *pflag = makeCombo({{"0 关闭（默认）", "0"}, {"1 开启", "1"}}, "0");
    bindAtRow(pmGrid, r++, tr("快速休眠使能"), "PFLAG", pflag, true,
              [pflag] { return pflag->currentData().toString(); },
              tr("开启后，LR/LSR 模式收到 PDATE 指定数据可快速进入低功耗"));

    pmGrid->setColumnStretch(1, 1);
    outer->addWidget(pmBox);

    // ---- 发送响应 / 信号 / 休眠数据 / 加密 ----
    auto *miscBox = new QGroupBox(tr("发送响应 / 信号 / 加密"));
    auto *miscGrid = new QGridLayout(miscBox);
    miscGrid->setHorizontalSpacing(6);
    miscGrid->setVerticalSpacing(6);
    r = 0;

    auto *sendok = makeCombo({{"0 关闭（默认）", "0"}, {"1 开启", "1"}}, "0");
    bindAtRow(miscGrid, r++, tr("发送完成回应"), "SENDOK", sendok, true,
              [sendok] { return sendok->currentData().toString(); },
              tr("开启后 LoRa 发送成功模块返回 SEND OK"));

    auto *sqt = makeSpin(100, 60000, 1000, QStringLiteral(" ms"));
    bindAtRow(miscGrid, r++, tr("信号周期上报"), "SQT", sqt, true,
              [sqt] { return QString::number(sqt->value()); },
              tr("AT+SQT 进入信号监听；AT+SQT=<ms> 让对端周期自动发送测试包（100~60000ms）"));
    // SQT 无参数查询是“进入监听”，单独补一个按钮
    auto *sqtListenBtn = new QPushButton(tr("监听 SQT"));
    sqtListenBtn->setToolTip(tr("发送 AT+SQT，接收数据时输出 ADDR/SNR/RSSI"));
    connect(sqtListenBtn, &QPushButton::clicked, this, [this] {
        sendAtCommand(QStringLiteral("AT+SQT"));
    });
    miscGrid->addWidget(sqtListenBtn, r - 1, 4);

    auto *pdateEdit = new QLineEdit(QStringLiteral("123456"));
    pdateEdit->setToolTip(tr("快速进入低功耗的数据内容，默认 123456"));
    auto *pdateStyle = makeCombo({{"ASCII", "ascii"}, {"HEX", "hex"}}, "ascii");
    {
        auto *holder = new QWidget;
        auto *h = new QHBoxLayout(holder);
        h->setContentsMargins(0, 0, 0, 0);
        h->addWidget(pdateEdit);
        h->addWidget(pdateStyle);
        bindAtRow(miscGrid, r++, tr("快速休眠数据"), "PDATE", holder, true,
                  [pdateEdit, pdateStyle] {
                      const QString data = pdateEdit->text().trimmed();
                      if (data.isEmpty())
                          return QString();
                      // ASCII 为默认格式，手册示例中仅显式带 hex
                      if (pdateStyle->currentData().toString() == QLatin1String("hex"))
                          return data + QStringLiteral(",hex");
                      return data;
                  },
                  tr("AT+PDATE=<data>[,hex]，模块收到该数据后快速进入低功耗"));
    }

    auto *keyEdit = new QLineEdit;
    keyEdit->setPlaceholderText(tr("32 个 HEX 字符（16 字节），只写不可查"));
    keyEdit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    bindAtRow(miscGrid, r++, tr("数据加密字"), "KEY", keyEdit, false,
              [this, keyEdit]() -> QString {
                  const QString key = keyEdit->text().trimmed();
                  static const QRegularExpression hex32(
                      QStringLiteral("^[0-9A-Fa-f]{32}$"));
                  if (!hex32.match(key).hasMatch()) {
                      QMessageBox::warning(this, tr("KEY 格式错误"),
                                           tr("加密字必须是 32 个 HEX 字符（16 字节），例如：\n"
                                              "3031323333435363738394142434445456"));
                      return {};
                  }
                  return key;
              },
              tr("AT+KEY=<key>，16 字节 HEX 字符串；为保障安全只能设置、不可查询"));

    miscGrid->setColumnStretch(1, 1);
    outer->addWidget(miscBox);

    outer->addStretch(1);

    auto *hint = new QLabel(tr(
        "提示：AT 指令自动以 CRLF 结尾；模块默认串口 115200 8N1。"
        "参数设置后需发送 CFGTF 保存，重启或 RELD 恢复出厂。"));
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color: gray;"));
    outer->addWidget(hint);

    scroll->setWidget(container);
    return scroll;
}

void MainWindow::createAtDock()
{
    m_atDock = new QDockWidget(tr("AT 指令（WH-L101）"), this);
    m_atDock->setObjectName(QStringLiteral("AtDock"));
    m_atDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    m_atDock->setWidget(buildAtPanel());
    m_atDock->setMinimumWidth(390);
    addDockWidget(Qt::RightDockWidgetArea, m_atDock);

    // 视图菜单可重新打开被关闭的面板
    QMenu *viewMenu = menuBar()->addMenu(tr("视图(&V)"));
    QAction *toggleAction = m_atDock->toggleViewAction();
    toggleAction->setText(tr("AT 指令面板"));
    viewMenu->addAction(toggleAction);
}
