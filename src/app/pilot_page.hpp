#pragma once
#include <QtWidgets>
#include <QProcess>
#include <QDir>
#include <QFileInfo>
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>

// Explicit developer-only pilot. The same reviewed/tested Python session is
// packaged as a separate local executable. No shell, saved key, endpoint
// default, auto-start, continuous mining, or retry.
class PilotPage final : public QWidget {
    QLineEdit *host,*worker;
    QSpinBox *port,*budget;
    QDoubleSpinBox *multiplier;
    QComboBox *transport;
    QCheckBox *attest;
    QPushButton *probe,*pilot;
    QLabel *status;
    QPlainTextEdit *output;
    QProcess* process;
    QByteArray stdoutData,stderrData;
    QString mode;
    static QString appFile(const QString& path) {
        return QDir(QCoreApplication::applicationDirPath()).filePath(path);
    }
    static QString executableSuffix() {
#ifdef Q_OS_WIN
        return ".exe";
#else
        return {};
#endif
    }
    static QString diagnosticPath() {
        return appFile("diagnostics/primminer-testnet/primminer-testnet"+executableSuffix());
    }
    static QString corePath() { return appFile("primminer-cli"+executableSuffix()); }
    static void collect(QByteArray& buffer,const QByteArray& data) {
        constexpr qsizetype maxOutput=32768;
        if(buffer.size()<maxOutput) buffer+=data.left(maxOutput-buffer.size());
    }
    void updateButtons() {
        bool idle=!busy(), available=QFileInfo::exists(diagnosticPath());
        bool ready=idle&&available&&attest->isChecked()&&!host->text().trimmed().isEmpty()&&port->value()>0;
        probe->setEnabled(ready);
        pilot->setEnabled(ready&&QFileInfo::exists(corePath())&&!worker->text().trimmed().isEmpty());
    }
    void finish(int code,QProcess::ExitStatus exitStatus) {
        collect(stdoutData,process->readAllStandardOutput());
        collect(stderrData,process->readAllStandardError());
        auto doc=QJsonDocument::fromJson(stdoutData);
        const auto result=doc.object();
        if(exitStatus!=QProcess::NormalExit) {
            status->setText("Diagnostic terminated unexpectedly. If a share was sent, its acceptance is unknown.");
        } else if(mode=="probe"&&code==0&&result.value("subscribed").toBool()&&!result.value("submitted").toBool()) {
            status->setText("Subscription succeeded — no wallet authorization or share submission.");
        } else if(mode=="pilot"&&code==0&&result.value("submitted").toBool()&&result.value("accepted").toBool()) {
            status->setText("Pool reported an accepted pilot share. Verify it in the operator's testnet logs.");
        } else if(mode=="pilot"&&code==3&&result.value("submitted").toBool()&&result.value("accepted").isNull()) {
            status->setText("Submission acknowledgement unknown — no automatic retry.");
        } else if(mode=="pilot"&&code==3&&!result.value("submitted").toBool()) {
            status->setText("No share submitted within the bounded CPU scan.");
        } else if(mode=="pilot"&&code==3) {
            status->setText("Pool did not accept the pilot share.");
        } else {
            status->setText("Diagnostic failed or returned an unexpected result. Review the output.");
        }
        output->setPlainText(QString::fromUtf8(stdoutData)+(stderrData.isEmpty()?QString():QStringLiteral("\n")+QString::fromUtf8(stderrData)));
        attest->setChecked(false); // each operation requires a fresh attestation
        updateButtons();
    }
    void begin(const QString& operation) {
        if(busy()||!attest->isChecked()||port->value()==0||host->text().trimmed().isEmpty()) return;
        if(operation=="pilot"&&worker->text().trimmed().isEmpty()) return;
        if(!QFileInfo::exists(diagnosticPath())||(operation=="pilot"&&!QFileInfo::exists(corePath()))) {
            status->setText("The diagnostic executable or reference engine is unavailable in this build.");return;
        }
        const QString endpoint=host->text().trimmed()+":"+QString::number(port->value());
        const QString msg=operation=="probe"
            ? QString("Connect to %1 using %2 and request a testnet subscription? No address or share will be sent.").arg(endpoint,transport->currentText())
            : QString("Authorize the public payout address with %1 using %2 and run a bounded scan of at most %3 CPU hashes? At most one candidate share will be submitted. No automatic retry.").arg(endpoint,transport->currentText(),QString::number(budget->value()));
        if(QMessageBox::question(this,"Confirm testnet-only "+operation,msg,QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
        mode=operation;stdoutData.clear();stderrData.clear();output->clear();
        QStringList args{operation,"--host",host->text().trimmed(),"--port",QString::number(port->value()),
                         "--transport",transport->currentData().toString(),"--confirm-testnet"};
        if(operation=="pilot") args<< "--worker"<<worker->text().trimmed()<<"--core"<<corePath()
            <<"--multiplier"<<QString::number(multiplier->value(),'g',16)<<"--hash-limit"<<QString::number(budget->value());
        status->setText(operation=="probe"?"Connecting to confirmed testnet listener…":"Bounded testnet pilot running…");
        process->setProgram(diagnosticPath());process->setArguments(args);
        process->setWorkingDirectory(QCoreApplication::applicationDirPath());
        process->start();updateButtons();
    }
public:
    explicit PilotPage(QWidget* parent=nullptr):QWidget(parent) {
        auto* root=new QVBoxLayout(this);root->setContentsMargins(24,12,24,12);root->setSpacing(10);
        auto* title=new QLabel("Testnet diagnostics");title->setObjectName("hero");root->addWidget(title);
        auto* notice=new QLabel("Developer-only ZEEV pilot. Enter operator-confirmed testnet connection details. It never uses private keys, starts automatically, or mines continuously.");notice->setWordWrap(true);notice->setObjectName("muted");root->addWidget(notice);
        auto* form=new QFormLayout;form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        host=new QLineEdit;host->setPlaceholderText("Confirmed Stratum hostname");host->setMaxLength(253);
        port=new QSpinBox;port->setRange(0,65535);port->setSpecialValueText("Not configured");port->setValue(0);
        transport=new QComboBox;transport->addItem("TLS (certificate checked)","tls");transport->addItem("TCP (plaintext; testnet only)","tcp");
        worker=new QLineEdit;worker->setPlaceholderText("Public testnet payout address (.worker optional)");worker->setMaxLength(123);
        multiplier=new QDoubleSpinBox;multiplier->setDecimals(8);multiplier->setRange(0.00000001,1000000);multiplier->setValue(1);
        budget=new QSpinBox;budget->setRange(1,1000000);budget->setValue(50000);
        form->addRow("Stratum host",host);form->addRow("Port",port);form->addRow("Transport",transport);form->addRow("Public payout address",worker);
        form->addRow("Operator-confirmed multiplier",multiplier);form->addRow("CPU hash limit",budget);root->addLayout(form);
        attest=new QCheckBox("I verified the listener is testnet-only with the pool operator, and the multiplier for a pilot.");
        root->addWidget(attest);
        auto* buttons=new QHBoxLayout;probe=new QPushButton("Probe pool (read-only)");pilot=new QPushButton("Run one-share pilot");pilot->setObjectName("primary");buttons->addWidget(probe);buttons->addWidget(pilot);buttons->addStretch();root->addLayout(buttons);
        status=new QLabel(QFileInfo::exists(diagnosticPath())?"Offline — configure the testnet listener.":"Diagnostic helper not packaged for this platform.");
        status->setWordWrap(true);status->setTextFormat(Qt::PlainText);root->addWidget(status);
        output=new QPlainTextEdit;output->setReadOnly(true);output->setPlaceholderText("Diagnostic result will appear here. No address is stored.");output->setMinimumHeight(90);root->addWidget(output,1);
        process=new QProcess(this);
        connect(host,&QLineEdit::textChanged,this,[this]{attest->setChecked(false);updateButtons();});
        connect(worker,&QLineEdit::textChanged,this,[this]{attest->setChecked(false);updateButtons();});
        connect(port,qOverload<int>(&QSpinBox::valueChanged),this,[this]{attest->setChecked(false);updateButtons();});
        connect(transport,&QComboBox::currentIndexChanged,this,[this]{attest->setChecked(false);updateButtons();});
        connect(multiplier,qOverload<double>(&QDoubleSpinBox::valueChanged),this,[this]{attest->setChecked(false);updateButtons();});
        connect(budget,qOverload<int>(&QSpinBox::valueChanged),this,[this]{attest->setChecked(false);updateButtons();});
        connect(attest,&QCheckBox::toggled,this,[this]{updateButtons();});
        connect(probe,&QPushButton::clicked,this,[this]{begin("probe");});
        connect(pilot,&QPushButton::clicked,this,[this]{begin("pilot");});
        connect(process,&QProcess::readyReadStandardOutput,this,[this]{collect(stdoutData,process->readAllStandardOutput());});
        connect(process,&QProcess::readyReadStandardError,this,[this]{collect(stderrData,process->readAllStandardError());});
        connect(process,&QProcess::stateChanged,this,[this](QProcess::ProcessState s){
            bool editable=s==QProcess::NotRunning;
            for(QWidget* widget:QList<QWidget*>{host,port,transport,worker,multiplier,budget,attest}) widget->setEnabled(editable);
            updateButtons();
        });
        connect(process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus s){finish(code,s);});
        connect(process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError err){
            if(err!=QProcess::FailedToStart)return;
            status->setText("Could not launch the packaged diagnostic. No automatic retry.");
            output->setPlainText(process->errorString());attest->setChecked(false);updateButtons();
        });
        updateButtons();
    }
    bool busy() const { return process->state()!=QProcess::NotRunning; }
    // Package smoke check: no socket is opened. Validate safe initial state
    // and launch only the diagnostic help from the bundle.
    bool smokeCheck() {
        if(busy()||attest->isChecked()||probe->isEnabled()||pilot->isEnabled()||!host->text().isEmpty()||port->value()!=0||
           !QFileInfo::exists(diagnosticPath())||!QFileInfo::exists(corePath())) return false;
        QProcess p;p.setProgram(diagnosticPath());p.setArguments({"--help"});p.start();
        if(!p.waitForStarted(10000))return false;
        if(!p.waitForFinished(20000)){p.kill();p.waitForFinished(5000);return false;}
        return p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0&&p.readAllStandardOutput().contains("--confirm-testnet");
    }
};
