#pragma once
#include "hardware.hpp"
#include <QtWidgets>
#include <QProcess>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <functional>
#include <thread>
#include <algorithm>

// Local computer only. No device-control commands, network discovery or mining.
class HardwarePage final : public QWidget {
    QLabel *status,*cpuStatus;
    QPushButton *discover;
    QPlainTextEdit* report;
    QProcess* query;
    QTimer timeout;
    QByteArray output;
    bool failed=false,overflow=false;
    std::function<void(bool)> smokeDone;
    static QString cliPath(){
#ifdef Q_OS_WIN
        return QDir(QCoreApplication::applicationDirPath()).filePath("primminer-cli.exe");
#else
        return QDir(QCoreApplication::applicationDirPath()).filePath("primminer-cli");
#endif
    }
    void drain(){
        constexpr qsizetype cap=256*1024;
        auto data=query->readAllStandardOutput();
        if(data.size()>cap-output.size()){
            overflow=true;query->kill();return;
        }
        output+=data;
        query->readAllStandardError(); // never present uncontrolled driver errors
    }
    void done(bool clean){
        timeout.stop();
        const bool ok=clean&&!failed&&!overflow&&output.contains("OpenCL GPU entries:")&&
            output.contains("GPU mining is not implemented.");
        status->setText(ok?"Local GPU query completed. GPU hashing is not available in this build.":
            "GPU query unavailable, failed or timed out. CPU operation is unaffected.");
        report->setPlainText(ok?QString::fromUtf8(output):
            QStringLiteral("No reliable GPU inventory result. You may retry manually."));
        discover->setEnabled(QFileInfo::exists(cliPath()));
        if(smokeDone){auto callback=std::move(smokeDone);callback(ok);}
    }
    void begin(){
        if(query->state()!=QProcess::NotRunning)return;
        if(!QFileInfo::exists(cliPath())){failed=true;done(false);return;}
        failed=false;overflow=false;output.clear();report->clear();
        status->setText("Querying local OpenCL driver…");discover->setEnabled(false);
        query->setProgram(cliPath());query->setArguments({"gpu-inventory"});
        query->setWorkingDirectory(QCoreApplication::applicationDirPath());
        timeout.start(10000);query->start();
    }
public:
    explicit HardwarePage(QWidget* parent=nullptr):QWidget(parent){
        auto* layout=new QVBoxLayout(this);layout->setContentsMargins(24,12,24,12);layout->setSpacing(14);
        auto* title=new QLabel("Local hardware");title->setObjectName("hero");layout->addWidget(title);
        auto* detail=new QLabel("This computer only. No network miners or remote device controls.");
        detail->setObjectName("muted");detail->setWordWrap(true);layout->addWidget(detail);
        auto* cpu=new QFrame;cpu->setObjectName("panel");auto* cl=new QVBoxLayout(cpu);
        auto* cpuTitle=new QLabel("CPU");cpuTitle->setObjectName("section");cl->addWidget(cpuTitle);
        const auto n=std::max(1u,std::thread::hardware_concurrency());
        auto* cpuInfo=new QLabel(QString("%1  ·  %2 logical workers reported  ·  Up to %3 CPU test workers")
             .arg(QSysInfo::currentCpuArchitecture()).arg(n).arg(std::min(32u,n)));
        cpuInfo->setWordWrap(true);cl->addWidget(cpuInfo);
        cpuStatus=new QLabel("Host CPU load: sampling…");cl->addWidget(cpuStatus);
        auto* limitation=new QLabel("CPU load is measured for the host, not only PrimMiner. Temperature and fan readings are unavailable.");
        limitation->setWordWrap(true);limitation->setObjectName("muted");cl->addWidget(limitation);
        layout->addWidget(cpu);
        auto* row=new QHBoxLayout;auto* gpuTitle=new QLabel("GPU compute devices");gpuTitle->setObjectName("section");
        row->addWidget(gpuTitle);row->addStretch();discover=new QPushButton("Discover local GPUs");discover->setObjectName("primary");
        row->addWidget(discover);layout->addLayout(row);
        status=new QLabel("Not queried. An optional OpenCL driver query lists local GPU entries only.");
        status->setWordWrap(true);status->setObjectName("muted");layout->addWidget(status);
        report=new QPlainTextEdit;report->setReadOnly(true);
        report->setPlaceholderText("Click Discover local GPUs to inspect driver-reported names, compute units and memory.");
        report->setMinimumHeight(120);layout->addWidget(report,1);
        query=new QProcess(this);timeout.setSingleShot(true);
        discover->setEnabled(QFileInfo::exists(cliPath()));
        if(!discover->isEnabled())status->setText("Local inspection helper not packaged for this platform.");
        connect(discover,&QPushButton::clicked,this,[this]{begin();});
        connect(&timeout,&QTimer::timeout,this,[this]{failed=true;query->kill();});
        connect(query,&QProcess::readyReadStandardOutput,this,[this]{drain();});
        connect(query,&QProcess::readyReadStandardError,this,[this]{query->readAllStandardError();});
        connect(query,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus s){
            drain();done(code==0&&s==QProcess::NormalExit);
        });
        connect(query,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){
            if(e==QProcess::FailedToStart){failed=true;done(false);}
        });
    }
    ~HardwarePage()override{
        timeout.stop();QObject::disconnect(query,nullptr,this,nullptr);
        if(query->state()!=QProcess::NotRunning){query->kill();query->waitForFinished(2000);}
    }
    void setCpuLoad(std::optional<double> percent){
        cpuStatus->setText(percent?QString("Host CPU load: %1%").arg(*percent,0,'f',1):QString("Host CPU load: unavailable / sampling"));
    }
    void smokeCheck(std::function<void(bool)> finished){
        if(query->state()!=QProcess::NotRunning||!discover->isEnabled()||!report->toPlainText().isEmpty()){
            finished(false);return;
        }
        smokeDone=std::move(finished);discover->click();
    }
};
