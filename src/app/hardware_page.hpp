#pragma once
#include "hardware.hpp"
#include "gpu_selfcheck.hpp"
#include <QtWidgets>
#include <QProcess>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <functional>
#include <thread>
#include <algorithm>

// Local computer only. No network discovery, remote devices or mining.
class HardwarePage final : public QWidget {
    QLabel *status,*cpuStatus;
    QPushButton *discover,*gpuTest,*cancel;
    QComboBox* gpuEntry;
    QPlainTextEdit* report;
    QProcess* query;
    QTimer timeout;
    QByteArray output;
    QString inventoryText;
    bool failed=false,overflow=false,checking=false,benchmarking=false,otherActive=false;
    bool cancelled=false,timedOut=false;
    std::function<void(bool)> smokeDone;
    std::function<bool()> canWork;
    std::function<void()> workChanged;
    static QString cliPath(){
#ifdef Q_OS_WIN
        return QDir(QCoreApplication::applicationDirPath()).filePath("primminer-cli.exe");
#else
        return QDir(QCoreApplication::applicationDirPath()).filePath("primminer-cli");
#endif
    }
    static QStringList completeEntries(const QString& text){
        if(text.contains("OpenCL query incomplete")||text.contains("OpenCL runtime unavailable"))return {};
        const auto header=QRegularExpression("^OpenCL GPU entries: ([0-9]+)$",QRegularExpression::MultilineOption).match(text);
        bool ok=false;const int count=header.captured(1).toInt(&ok);
        if(!ok||count<1||count>64)return {};
        QStringList names;
        auto matches=QRegularExpression("^([0-9]+)\\. (.+)$",QRegularExpression::MultilineOption).globalMatch(text);
        while(matches.hasNext()){
            const auto m=matches.next();
            if(m.captured(1).toInt()!=names.size()+1||names.size()>=count)return {};
            names<<m.captured(2);
        }
        if(names.size()!=count)return {};
        return names;
    }
    void updateControls(){
        const bool idle=!checking&&!otherActive&&QFileInfo::exists(cliPath());
        discover->setEnabled(idle);
        gpuEntry->setEnabled(idle&&gpuEntry->count()>0);
        gpuTest->setEnabled(idle&&gpuEntry->count()>0);
        cancel->setEnabled(benchmarking&&!cancelled&&!timedOut);
    }
    void drain(){
        constexpr qsizetype cap=256*1024;
        const auto data=query->readAllStandardOutput();
        if(data.size()>cap-output.size()){
            overflow=true;query->kill();return;
        }
        output+=data;
        query->readAllStandardError();
    }
    void done(bool clean){
        if(!checking)return;
        timeout.stop();
        const bool wasBenchmark=benchmarking;
        const bool baseOk=clean&&!failed&&!overflow&&!cancelled&&!timedOut;
        bool ok=false;
        if(wasBenchmark){
            ok=baseOk&&output.contains("Verified digests: 68\n")&&
                output.contains("Verified benchmark digests: 4096\n")&&output.contains("Batch dispatch + read rate:")&&
                output.contains("Bounded offline sample only");
            status->setText(ok?"GPU benchmark completed. All digests verified. Rediscover before another test.":
                cancelled?"GPU test cancelled — no result accepted. Rediscover before retrying.":
                timedOut?"GPU test timed out — no result accepted. Rediscover before retrying.":
                "GPU benchmark failed or unavailable. No benchmark result accepted.");
            report->setPlainText(inventoryText+"\n\n"+QString::fromUtf8(output));
            // Require a fresh discovery and explicit command for every test.
            gpuEntry->clear();
        }else{
            ok=baseOk&&output.contains("OpenCL GPU entries:")&&output.contains("GPU mining is not implemented.");
            inventoryText=ok?QString::fromUtf8(output):QString();
            if(ok)inventoryText.replace("\r\n","\n");
            gpuEntry->clear();const auto names=completeEntries(inventoryText);
            for(int i=0;i<names.size();++i)gpuEntry->addItem(QString("%1. %2").arg(i+1).arg(names[i]),i+1);
            status->setText(ok?(names.isEmpty()?"Local GPU query completed. No complete GPU entries available for testing.":
                "Local GPU query completed. Select an entry for an explicit offline benchmark."):
                "GPU query unavailable, failed or timed out. CPU operation is unaffected.");
            report->setPlainText(ok?inventoryText:QStringLiteral("No reliable GPU inventory result. You may retry manually."));
        }
        benchmarking=false;checking=false;updateControls();
        if(wasBenchmark&&workChanged)workChanged();
        if(smokeDone){auto callback=std::move(smokeDone);callback(ok);}
    }
    void begin(bool benchmark){
        if(checking||otherActive||query->state()!=QProcess::NotRunning||!QFileInfo::exists(cliPath()))return;
        if(benchmark){
            if(gpuEntry->currentIndex()<0||(canWork&&!canWork()))return;
            const auto selected=gpuEntry->currentText();
            const auto message=QString("Run a short offline test on %1? The test first verifies 68 fixed digests, "
                "then measures at most 4096 synthetic hashes in eight bounded batches. Every digest is compared "
                "with the CPU reference. No share, wallet or pool connection. Temperature and power monitoring "
                "are unavailable; cancel if your computer becomes unstable.").arg(selected);
            QMessageBox confirmation(QMessageBox::Question,"Confirm local GPU benchmark",message,
                QMessageBox::Yes|QMessageBox::No,this);
            confirmation.setTextFormat(Qt::PlainText);confirmation.setDefaultButton(QMessageBox::No);
            if(confirmation.exec()!=QMessageBox::Yes)return;
            if(checking||otherActive||(canWork&&!canWork())||gpuEntry->currentIndex()<0)return;
        }
        failed=false;overflow=false;cancelled=false;timedOut=false;output.clear();
        checking=true;benchmarking=benchmark;
        const int index=gpuEntry->currentData().toInt();
        if(!benchmark){gpuEntry->clear();report->clear();inventoryText.clear();}
        status->setText(benchmark?"Running bounded GPU benchmark and CPU verification…":"Querying local OpenCL driver…");
        updateControls();
        if(benchmark&&workChanged)workChanged();
        query->setProgram(cliPath());
        query->setArguments(benchmark?QStringList{"gpu-benchmark",QString::number(index)}:QStringList{"gpu-inventory"});
        query->setWorkingDirectory(QCoreApplication::applicationDirPath());
        timeout.start(benchmark?30000:10000);query->start();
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
        auto* controls=new QHBoxLayout;controls->addWidget(new QLabel("GPU entry"));
        gpuEntry=new QComboBox;gpuEntry->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);controls->addWidget(gpuEntry,1);
        gpuTest=new QPushButton("Run GPU benchmark");gpuTest->setObjectName("primary");controls->addWidget(gpuTest);
        cancel=new QPushButton("Cancel GPU test");controls->addWidget(cancel);layout->addLayout(controls);
        status=new QLabel("Not queried. Discover local GPU entries before testing.");
        status->setWordWrap(true);status->setObjectName("muted");layout->addWidget(status);
        report=new QPlainTextEdit;report->setReadOnly(true);
        report->setPlaceholderText("Discover local GPUs, then select one for a bounded offline benchmark.");
        report->setMinimumHeight(120);layout->addWidget(report,1);
        query=new QProcess(this);timeout.setSingleShot(true);updateControls();
        if(!discover->isEnabled())status->setText("Local inspection helper not packaged for this platform.");
        connect(discover,&QPushButton::clicked,this,[this]{begin(false);});
        connect(gpuTest,&QPushButton::clicked,this,[this]{begin(true);});
        connect(cancel,&QPushButton::clicked,this,[this]{cancelBenchmark();});
        connect(&timeout,&QTimer::timeout,this,[this]{timedOut=true;failed=true;query->kill();updateControls();});
        connect(query,&QProcess::readyReadStandardOutput,this,[this]{drain();});
        connect(query,&QProcess::readyReadStandardError,this,[this]{query->readAllStandardError();});
        connect(query,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus s){
            drain();output.replace("\r\n","\n");done(code==0&&s==QProcess::NormalExit);
        });
        connect(query,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){
            if(e==QProcess::FailedToStart){failed=true;done(false);}
        });
    }
    ~HardwarePage()override{
        timeout.stop();QObject::disconnect(query,nullptr,this,nullptr);
        if(query->state()!=QProcess::NotRunning){query->kill();query->waitForFinished(2000);}
    }
    bool benchmarkActive()const{return benchmarking;}
    void setOtherWorkActive(bool active){otherActive=active;updateControls();}
    void configureWorkGuards(std::function<bool()> can,std::function<void()> changed){canWork=std::move(can);workChanged=std::move(changed);}
    void cancelBenchmark(){
        if(!benchmarking||cancelled||timedOut)return;
        cancelled=true;query->kill();updateControls();
    }
    void setCpuLoad(std::optional<double> percent){
        cpuStatus->setText(percent?QString("Host CPU load: %1%").arg(*percent,0,'f',1):QString("Host CPU load: unavailable / sampling"));
    }
    void smokeCheck(std::function<void(bool)> finished){
        // Exercise the real parser without launching any GPU workload.
        if(completeEntries("OpenCL GPU entries: 2\n1. Fixture A\n2. Fixture B\n").size()!=2||
           !completeEntries("OpenCL query incomplete\nOpenCL GPU entries: 1\n1. Fixture\n").isEmpty()||
           !completeEntries("OpenCL GPU entries: 2\n1. Fixture\n").isEmpty()||
           !completeEntries("OpenCL GPU entries: 1\n2. Fixture\n").isEmpty()||
           query->state()!=QProcess::NotRunning||!discover->isEnabled()||gpuTest->isEnabled()||
           cancel->isEnabled()||!report->toPlainText().isEmpty()){
            finished(false);return;
        }
        smokeDone=std::move(finished);discover->click();
    }
};
