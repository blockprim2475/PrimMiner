#pragma once
#include <QtWidgets>
#include <QProcess>
#include <QDir>
#include <QFileInfo>
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>

// Explicit developer-only pilot. The same reviewed/tested Python session is
// packaged as an app-local executable. No saved key or shell; a prefilled
// preset never connects automatically. No continuous mining or retry.
class PilotPage final : public QWidget {
    QLineEdit *host,*worker;
    QSpinBox *port,*budget;
    QDoubleSpinBox *multiplier;
    QComboBox *transport,*profile;
    QCheckBox *attest,*payoutAttest;
    QPushButton *probe,*pilot;
    QLabel *status;
    QPlainTextEdit *output;
    QProcess* process;
    QByteArray stdoutData,stderrData;
    QString mode,probedEndpoint;
    bool localCpuActive=false;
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
    QString endpointKey() const {
        return host->text().trimmed().toLower()+":"+QString::number(port->value())+":"+transport->currentData().toString();
    }
    bool cpuListener() const {
        if(host->text().trimmed().toLower()=="testpool.zeevcoin.com"||
           host->text().trimmed().toLower()=="testpool.zeevcoin.com.")
            return port->value()==13037;
        return profile->currentData().toInt()==0; // custom testnet CPU listener
    }
    void invalidateConnection() {
        probedEndpoint.clear();attest->setChecked(false);payoutAttest->setChecked(false);updateButtons();
    }
    void applyProfile() {
        const int preset=profile->currentData().toInt();
        bool custom=preset==0;
        host->setReadOnly(!custom);port->setReadOnly(!custom);
        transport->setEnabled(custom&&!busy());
        if(custom) {
            host->clear();port->setValue(0);transport->setCurrentIndex(0);
        } else {
            host->setText("testpool.zeevcoin.com");port->setValue(preset);transport->setCurrentIndex(1);
        }
        invalidateConnection();
        status->setText(custom?"Offline — enter an operator-confirmed testnet CPU listener.":
            (cpuListener()?"Offline — published CPU testnet profile. Probe first; no shares sent.":
                           "Offline — published testnet profile. Probe only; accelerator support is not implemented."));
    }
    void updateButtons() {
        bool idle=!busy()&&!localCpuActive, available=QFileInfo::exists(diagnosticPath()), cpu=cpuListener();
        bool ready=idle&&available&&attest->isChecked()&&!host->text().trimmed().isEmpty()&&port->value()>0;
        probe->setEnabled(ready);
        bool probed=!probedEndpoint.isEmpty()&&probedEndpoint==endpointKey();
        payoutAttest->setEnabled(idle&&cpu&&probed);
        pilot->setEnabled(ready&&cpu&&probed&&payoutAttest->isChecked()&&QFileInfo::exists(corePath())&&!worker->text().trimmed().isEmpty());
    }
    void finish(int code,QProcess::ExitStatus exitStatus) {
        collect(stdoutData,process->readAllStandardOutput());
        collect(stderrData,process->readAllStandardError());
        auto doc=QJsonDocument::fromJson(stdoutData);
        const auto result=doc.object();
        if(exitStatus!=QProcess::NormalExit) {
            status->setText("Diagnostic terminated unexpectedly. If a share was sent, its acceptance is unknown.");
        } else if(mode=="probe"&&code==0&&result.value("subscribed").toBool()&&!result.value("submitted").toBool()) {
            probedEndpoint=endpointKey();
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
        attest->setChecked(false); payoutAttest->setChecked(false); // each operation requires fresh confirmation
        updateButtons();
    }
    void begin(const QString& operation) {
        if(localCpuActive||busy()||!attest->isChecked()||port->value()==0||host->text().trimmed().isEmpty()) return;
        if(operation=="pilot"&&(!cpuListener()||!payoutAttest->isChecked()||probedEndpoint.isEmpty()||probedEndpoint!=endpointKey()||worker->text().trimmed().isEmpty())) return;
        if(!QFileInfo::exists(diagnosticPath())||(operation=="pilot"&&!QFileInfo::exists(corePath()))) {
            status->setText("The diagnostic executable or reference engine is unavailable in this build.");return;
        }
        const QString endpoint=host->text().trimmed()+":"+QString::number(port->value());
        const QString msg=operation=="probe"
            ? QString("Connect to %1 using %2 and request a testnet subscription? No address or share will be sent.").arg(endpoint,transport->currentText())
            : QString("Authorize the public payout address with %1 using %2 and run a bounded scan of at most %3 CPU hashes? At most one candidate share will be submitted. No automatic retry.").arg(endpoint,transport->currentText(),QString::number(budget->value()));
        if(QMessageBox::question(this,"Confirm testnet-only "+operation,msg,QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
        mode=operation;stdoutData.clear();stderrData.clear();output->clear();
        if(operation=="probe")probedEndpoint.clear();
        QStringList args{operation,"--host",host->text().trimmed(),"--port",QString::number(port->value()),
                         "--transport",transport->currentData().toString(),"--confirm-testnet"};
        if(operation=="pilot") args<< "--confirm-payout"<<"--worker"<<worker->text().trimmed()<<"--core"<<corePath()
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
        auto* notice=new QLabel("Developer-only testnet diagnostics. Select a published listener or enter a custom testnet CPU endpoint. GPU and ASIC profiles support subscription probes only.");notice->setWordWrap(true);notice->setObjectName("muted");root->addWidget(notice);
        auto* form=new QFormLayout;form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        profile=new QComboBox;
        profile->addItem("ZEEV testnet · CPU",13037);
        profile->addItem("ZEEV testnet · GPU (probe only)",13038);
        profile->addItem("ZEEV testnet · ASIC (probe only)",13039);
        profile->addItem("ZEEV testnet · High-performance ASIC (probe only)",13040);
        profile->addItem("Custom testnet CPU listener",0);
        host=new QLineEdit;host->setPlaceholderText("Confirmed Stratum hostname");host->setMaxLength(253);
        port=new QSpinBox;port->setRange(0,65535);port->setSpecialValueText("Not configured");port->setValue(0);
        transport=new QComboBox;transport->addItem("TLS (certificate checked)","tls");transport->addItem("TCP (plaintext; testnet only)","tcp");
        worker=new QLineEdit;worker->setPlaceholderText("Public testnet payout address (.worker optional)");worker->setMaxLength(123);
        multiplier=new QDoubleSpinBox;multiplier->setDecimals(8);multiplier->setRange(0.00000001,1000000);multiplier->setValue(1);
        budget=new QSpinBox;budget->setRange(1,1000000);budget->setValue(50000);
        form->addRow("Connection profile",profile);form->addRow("Stratum host",host);form->addRow("Port",port);form->addRow("Transport",transport);form->addRow("Public payout address",worker);
        form->addRow("Operator-confirmed multiplier",multiplier);form->addRow("CPU hash limit",budget);root->addLayout(form);
        attest=new QCheckBox("I confirm this is a testnet-only endpoint; no automatic connection.");
        payoutAttest=new QCheckBox("I independently verified my testnet wallet address and the CPU pool multiplier.");
        root->addWidget(attest);root->addWidget(payoutAttest);
        auto* buttons=new QHBoxLayout;probe=new QPushButton("Probe pool (read-only)");pilot=new QPushButton("Run one-share pilot");pilot->setObjectName("primary");buttons->addWidget(probe);buttons->addWidget(pilot);buttons->addStretch();root->addLayout(buttons);
        status=new QLabel(QFileInfo::exists(diagnosticPath())?"Offline — configure the testnet listener.":"Diagnostic helper not packaged for this platform.");
        status->setWordWrap(true);status->setTextFormat(Qt::PlainText);root->addWidget(status);
        output=new QPlainTextEdit;output->setReadOnly(true);output->setPlaceholderText("Diagnostic result will appear here. No address is stored.");output->setMinimumHeight(90);root->addWidget(output,1);
        process=new QProcess(this);
        connect(host,&QLineEdit::textChanged,this,[this]{invalidateConnection();});
        connect(worker,&QLineEdit::textChanged,this,[this]{attest->setChecked(false);payoutAttest->setChecked(false);updateButtons();});
        connect(port,qOverload<int>(&QSpinBox::valueChanged),this,[this]{invalidateConnection();});
        connect(transport,&QComboBox::currentIndexChanged,this,[this]{invalidateConnection();});
        connect(profile,&QComboBox::currentIndexChanged,this,[this]{applyProfile();});
        connect(multiplier,qOverload<double>(&QDoubleSpinBox::valueChanged),this,[this]{attest->setChecked(false);payoutAttest->setChecked(false);updateButtons();});
        connect(budget,qOverload<int>(&QSpinBox::valueChanged),this,[this]{attest->setChecked(false);updateButtons();});
        connect(attest,&QCheckBox::toggled,this,[this]{updateButtons();});
        connect(payoutAttest,&QCheckBox::toggled,this,[this]{updateButtons();});
        connect(probe,&QPushButton::clicked,this,[this]{begin("probe");});
        connect(pilot,&QPushButton::clicked,this,[this]{begin("pilot");});
        connect(process,&QProcess::readyReadStandardOutput,this,[this]{collect(stdoutData,process->readAllStandardOutput());});
        connect(process,&QProcess::readyReadStandardError,this,[this]{collect(stderrData,process->readAllStandardError());});
        connect(process,&QProcess::stateChanged,this,[this](QProcess::ProcessState s){
            bool editable=s==QProcess::NotRunning;
            for(QWidget* widget:QList<QWidget*>{profile,host,port,worker,multiplier,budget,attest}) widget->setEnabled(editable);
            transport->setEnabled(editable&&profile->currentData().toInt()==0);
            updateButtons();
        });
        connect(process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus s){finish(code,s);});
        connect(process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError err){
            if(err!=QProcess::FailedToStart)return;
            status->setText("Could not launch the packaged diagnostic. No automatic retry.");
            output->setPlainText(process->errorString());attest->setChecked(false);payoutAttest->setChecked(false);updateButtons();
        });
        applyProfile();
    }
    bool busy() const { return process->state()!=QProcess::NotRunning; }
    void setLocalCpuActive(bool active) { localCpuActive=active;updateButtons(); }

    // Package smoke check: no socket is opened. Validate safe initial state
    // and launch only the diagnostic help from the bundle.
    bool smokeCheck() {
        if(busy()||attest->isChecked()||payoutAttest->isChecked()||probe->isEnabled()||pilot->isEnabled()||
           host->text()!="testpool.zeevcoin.com"||port->value()!=13037||transport->currentData().toString()!="tcp"||
           !QFileInfo::exists(diagnosticPath())||!QFileInfo::exists(corePath())) return false;
        // Offline exercise each published preset; no network or credentials.
        for(int i=0;i<4;++i) {
            profile->setCurrentIndex(i);
            if(host->text()!="testpool.zeevcoin.com"||port->value()!=13037+i||transport->currentData().toString()!="tcp"||
               (i==0)!=cpuListener()||!host->isReadOnly()||!port->isReadOnly()||attest->isChecked()||payoutAttest->isChecked()||
               probe->isEnabled()||pilot->isEnabled()) return false;
        }
        profile->setCurrentIndex(4);
        if(!host->text().isEmpty()||port->value()!=0||host->isReadOnly()||port->isReadOnly()||!transport->isEnabled())return false;
        profile->setCurrentIndex(0);
        QProcess p;p.setProgram(diagnosticPath());p.setArguments({"--help"});p.start();
        if(!p.waitForStarted(10000))return false;
        if(!p.waitForFinished(20000)){p.kill();p.waitForFinished(5000);return false;}
        return p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0&&p.readAllStandardOutput().contains("--confirm-payout");
    }
};
