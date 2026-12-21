#pragma once
#include "hardware.hpp"
#include "gpu_selfcheck.hpp"
#include <QtWidgets>
#include <QProcess>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QPainter>
#include <QPainterPath>
#include <QDateTime>
#include <cmath>
#include <vector>
#include <functional>
#include <thread>
#include <algorithm>

// Measured samples only. Display the entire bounded diagnostic, no extrapolation.
class GpuSampleChart final:public QWidget{
    struct Point{double second,rate,temp;};
    std::vector<Point> points;
    double span=5.0;
public:
    explicit GpuSampleChart(QWidget* parent=nullptr):QWidget(parent){setFixedHeight(94);hide();}
    void reset(double seconds){points.clear();span=seconds;hide();update();}
    std::size_t sampleCount()const{return points.size();}
    void record(double second,double rate,double temp){
        if(!std::isfinite(second)||!std::isfinite(rate)||!std::isfinite(temp)||second<0||rate<0||temp<0||temp>125||points.size()>=512)return;
        if(!points.empty()&&second<points.back().second)return;
        points.push_back({second,rate,temp});show();update();
    }
protected:
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);const auto fg=palette().color(QPalette::WindowText);
        const double half=width()/2.0;double rateMax=1;
        for(auto v:points)rateMax=std::max(rateMax,v.rate);
        const double xMax=std::max(span,points.empty()?0.0:points.back().second);
        for(int col=0;col<2;++col){
            const QRectF rect(col*half+6,22,half-18,height()-42);const double ymax=col?75:rateMax;
            p.setPen(fg);p.drawText(QRectF(col*half+6,0,half-12,20),Qt::AlignLeft|Qt::AlignVCenter,
                col?"GPU temperature (0–75 C)":QString("Verified rate (0–%1 H/s)").arg(rateMax,0,'f',0));
            p.setPen(QPen(QColor("#59544f"),1));p.drawRect(rect);
            QPainterPath path;bool first=true;p.save();p.setClipRect(rect.adjusted(-2,-2,2,2));
            p.setPen(QPen(col?QColor("#d9c7ae"):QColor("#c28d69"),2));
            for(auto v:points){
                const QPointF pt(rect.left()+rect.width()*v.second/xMax,rect.bottom()-rect.height()*(col?v.temp:v.rate)/ymax);
                if(first){path.moveTo(pt);first=false;}else path.lineTo(pt);p.drawEllipse(pt,1.5,1.5);
            }
            p.drawPath(path);p.restore();p.setPen(fg);
            p.drawText(QRectF(rect.left(),rect.bottom()+2,rect.width(),18),Qt::AlignLeft,"0 s");
            p.drawText(QRectF(rect.left(),rect.bottom()+2,rect.width(),18),Qt::AlignRight,QString("%1 s").arg(xMax,0,'f',1));
        }
    }
};

// Local computer only. No network discovery, remote devices or mining.
class HardwarePage final : public QWidget {
    QLabel *status,*cpuStatus,*cpuThermalStatus;
    QPushButton *cpuThermalToggle,*cpuThermalDetails;
    QProcess* cpuThermalQuery;
    QTimer cpuPoll,cpuTimeout;
    QByteArray cpuThermalOutput;
    QString cpuThermalReport;
    QStringList cpuThermalHistory;
    std::optional<double> cpuThermalPeak;
    bool cpuMonitoring=false,cpuThermalFailed=false;
    QPushButton *discover,*gpuTest,*cancel,*telemetry,*monitored,*sustained,*targetSearch;
    QSpinBox* duration;
    QPushButton *durationDown,*durationUp;
    QComboBox* intensity;
    QComboBox* verificationWorkers;
    QComboBox* diagnosticBudget;
    QLabel* live;
    GpuSampleChart* chart;
    qsizetype sampleOffset=0;
    enum class Mode{Inventory,Benchmark,Telemetry,Monitored,Sustained,TargetSearch,Refresh};
    static bool isMonitored(Mode m){return m==Mode::Monitored||m==Mode::Sustained;}
    int refreshIndex=-1;
    Mode mode=Mode::Inventory;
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
    static QStringList thermalHeader(const QString& text){
        // CLI output has a fixed header; malformed or partial snapshots aren't displayed.
        auto lines=text.split('\n');
        if(lines.size()<5||!lines[0].startsWith("CPU temperature: ")||
           !lines[1].startsWith("CPU thermal source: ")||
           !lines[2].startsWith("System thermal state: ")||
           !lines[3].startsWith("CPU thermal sensor entries: ")||
           !text.contains("Advisory read-only telemetry; no freshness or thermal safety guarantee."))return {};
        static const QRegularExpression re(R"(^CPU temperature: ([0-9]+(?:\.[0-9])?) C \(highest reported physical sensor\)$)");
        const auto m=re.match(lines[0]);
        if(lines[0]!="CPU temperature: Unavailable"){
            bool ok=false;const double temp=m.captured(1).toDouble(&ok);
            if(!m.hasMatch()||!ok||!std::isfinite(temp)||temp<=0||temp>150)return {};
        }
        return lines.mid(0,3);
    }
    void drainCpuThermal(){
        const auto part=cpuThermalQuery->readAllStandardOutput();
        if(part.size()>48*1024-cpuThermalOutput.size()){
            cpuThermalFailed=true;cpuThermalQuery->kill();return;
        }
        cpuThermalOutput+=part;
        cpuThermalQuery->readAllStandardError();
    }
    void sampleCpuThermal(){
        if(!cpuMonitoring||cpuThermalQuery->state()!=QProcess::NotRunning)return;
        cpuThermalOutput.clear();cpuThermalFailed=false;
        cpuThermalQuery->setProgram(cliPath());
        cpuThermalQuery->setArguments({"cpu-thermal"});
        cpuThermalQuery->setWorkingDirectory(QCoreApplication::applicationDirPath());
        // The provider runs out of process. A stalled platform query can't block the GUI.
        cpuTimeout.start(3500);cpuThermalQuery->start();
    }
    void finishCpuThermal(bool successful){
        cpuTimeout.stop();
        if(!cpuMonitoring)return;
        const auto stamp=QDateTime::currentDateTime().toString("HH:mm:ss.zzz");
        auto text=QString::fromUtf8(cpuThermalOutput);text.replace("\r\n","\n");
        auto header=successful&&!cpuThermalFailed?thermalHeader(text):QStringList{};
        if(header.isEmpty()){
            cpuThermalStatus->setText("CPU temperature: Unavailable (sensor query failed or timed out)");
            cpuThermalReport=stamp+"  CPU sensor query failed or timed out. No current reading accepted.";
            cpuThermalHistory<<cpuThermalReport;
        }else{
            auto first=header[0];
            static const QRegularExpression value(R"(^CPU temperature: ([0-9]+(?:\.[0-9])?) C)");
            const auto m=value.match(first);
            if(m.hasMatch()){
                const double temp=m.captured(1).toDouble();
                if(!cpuThermalPeak||temp>*cpuThermalPeak)cpuThermalPeak=temp;
                first=QString("CPU temperature: %1 C | Peak sampled: %2 C").arg(temp,0,'f',1).arg(*cpuThermalPeak,0,'f',1);
            }
            if(!m.hasMatch())first+=" (no compatible physical CPU reading exposed)";
            cpuThermalStatus->setText(first+"  |  "+header[2]+"\n"+header[1]+"  |  Queried "+stamp);
            cpuThermalReport=stamp+"\n"+text;
            cpuThermalHistory<<stamp+"  "+header[0]+"  |  "+header[2]+"  |  "+header[1];
        }
        while(cpuThermalHistory.size()>60)cpuThermalHistory.removeFirst();
        cpuThermalDetails->setEnabled(true);
    }
    void toggleCpuThermal(){
        if(cpuMonitoring){
            cpuMonitoring=false;cpuPoll.stop();cpuTimeout.stop();
            if(cpuThermalQuery->state()!=QProcess::NotRunning)cpuThermalQuery->kill();
            cpuThermalToggle->setText("Start CPU monitor");
            cpuThermalStatus->setText("CPU temperature: Unavailable (monitor stopped)");
            return;
        }
        if(!QFileInfo::exists(cliPath())||cpuThermalQuery->state()!=QProcess::NotRunning)return;
        cpuMonitoring=true;cpuThermalPeak.reset();cpuThermalReport.clear();cpuThermalHistory.clear();
        cpuThermalDetails->setEnabled(false);
        cpuThermalToggle->setText("Stop CPU monitor");cpuThermalStatus->setText("CPU temperature: Unavailable (querying...)");
        cpuPoll.start(1000);sampleCpuThermal();
    }
    void showCpuThermal(){
        QDialog dialog(this);dialog.setWindowTitle("CPU thermal readings");dialog.resize(700,490);
        auto* l=new QVBoxLayout(&dialog);auto* text=new QPlainTextEdit;
        text->setReadOnly(true);text->setPlainText("A completed query with no compatible physical CPU sensor value is not a polling failure. Failed or timed-out queries are reported separately. PrimMiner does not install a sensor driver.\n\nLast completed query (not necessarily a fresh sensor sample):\n"+cpuThermalReport+
            "\n\nRecent query history (up to 60, not synchronized to GPU batches):\n"+cpuThermalHistory.join("\n"));
        l->addWidget(text);auto* close=new QPushButton("Close");l->addWidget(close);
        connect(close,&QPushButton::clicked,&dialog,&QDialog::accept);dialog.exec();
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
        const bool selected=idle&&gpuEntry->currentIndex()>=0;
        gpuEntry->setEnabled(idle&&gpuEntry->count()>0);
        gpuTest->setEnabled(selected);
        telemetry->setEnabled(selected);
        monitored->setEnabled(selected);
        sustained->setEnabled(selected);
        targetSearch->setEnabled(selected);
        monitored->setToolTip(!idle?"Wait for the current operation to finish.":!selected?
            "Discover local GPUs and select an entry first.":"Run an explicit bounded offline diagnostic with the current settings.");
        duration->setEnabled(idle);
        durationDown->setEnabled(idle&&duration->value()>duration->minimum());
        durationUp->setEnabled(idle&&duration->value()<duration->maximum());
        intensity->setEnabled(idle);verificationWorkers->setEnabled(idle);diagnosticBudget->setEnabled(idle);
        cancel->setEnabled(benchmarking&&mode!=Mode::Refresh&&!cancelled&&!timedOut);
    }
    void drain(){
        constexpr qsizetype cap=256*1024;
        const auto data=query->readAllStandardOutput();
        if(data.size()>cap-output.size()){
            overflow=true;query->kill();return;
        }
        output+=data;
        if(isMonitored(mode)){
            while(true){
                const auto end=output.indexOf('\n',sampleOffset);
                if(end<0)break;
                const auto line=QString::fromUtf8(output.mid(sampleOffset,end-sampleOffset)).trimmed();sampleOffset=end+1;
                if(!line.startsWith("GPU sample:"))continue;
                live->setText(line);
                static const QRegularExpression re(R"(^GPU sample: ([0-9.]+) s \| [0-9]+ verified \| ([0-9.]+) H/s \| Temperature: ([0-9]+) C)");
                const auto m=re.match(line);if(m.hasMatch())chart->record(m.captured(1).toDouble(),m.captured(2).toDouble(),m.captured(3).toDouble());
            }
        }
        query->readAllStandardError();
    }
    void populateEntries(const QStringList& names,int index){
        const QSignalBlocker blocker(gpuEntry);
        gpuEntry->clear();
        for(int i=0;i<names.size();++i)gpuEntry->addItem(QString("%1. %2").arg(i+1).arg(names[i]),i+1);
        gpuEntry->setCurrentIndex(index);
    }
    QStringList monitoredArguments(int index,Mode requested=Mode::Monitored)const{
        if(requested==Mode::Sustained)return {"gpu-monitored-60",QString::number(index),
            QString::number(intensity->currentData().toInt()),QString::number(verificationWorkers->currentData().toInt()),
            "--confirm-local-gpu"};
        return {"gpu-monitored-test",QString::number(index),QString::number(duration->value()),
            QString::number(intensity->currentData().toInt()),QString::number(verificationWorkers->currentData().toInt()),
            QString::number(diagnosticBudget->currentData().toUInt())};
    }
    // Return true only to schedule a read-only refresh after a successful monitored test.
    // Keep the work guard held until that refresh finishes; no GPU work is auto-started.
    bool done(bool clean){
        if(!checking)return false;
        timeout.stop();
        const bool wasBenchmark=benchmarking;
        const bool baseOk=clean&&!failed&&!overflow&&!cancelled&&!timedOut;
        bool ok=false;
        if(mode==Mode::Refresh){
            const auto fresh=baseOk&&output.contains(primminer::gpu_inventory_notice)?QString::fromUtf8(output):QString();
            const auto names=completeEntries(fresh);
            // The inventory is ordinal-based, not a physical identity certificate. Restore the
            // previous ordinal only for an unchanged complete listing and a unique name.
            const bool restore=fresh==inventoryText&&refreshIndex>=0&&refreshIndex<names.size()&&
                names.count(names[refreshIndex])==1;
            inventoryText=fresh;
            populateEntries(names,restore?refreshIndex:-1);
            refreshIndex=-1;
            status->setText(restore?"Monitored diagnostic completed. GPU inventory refreshed; ready for another test.":
                names.isEmpty()?"Monitored diagnostic completed. GPU refresh unavailable; discover local GPUs before retrying.":
                "Monitored diagnostic completed. GPU selection needs confirmation; select an entry before another test.");
            // Preserve the completed summary and charts, even if refresh fails.
            if(!restore&&!names.isEmpty())report->appendPlainText("\nRefreshed GPU inventory:\n"+fresh);
            ok=restore;
        }else if(mode==Mode::Telemetry){
            ok=baseOk&&output.contains("Exact OpenCL-to-NVML device identity matched.");
            status->setText(ok?"Read-only telemetry sampled. Values can change; the monitored test checks again before dispatch.":
                "Exact GPU telemetry unavailable. Monitored test cannot run without a valid temperature.");
            report->setPlainText(inventoryText+"\n\n"+QString::fromUtf8(output));
        }else if(isMonitored(mode)){
            ok=baseOk&&output.contains("Monitored offline test completed; all digests matched CPU reference.")&&
                output.contains("Verified digests: 68\n")&&output.contains("Verified monitored rate:")&&
                output.contains("Largest batch:")&&output.contains("CPU verification rate:")&&
                output.contains("Effective CPU verification workers:")&&output.contains("Diagnostic hash cap:")&&
                output.contains("Bounded offline sample only");
            if(mode==Mode::Sustained)ok=ok&&
                output.contains("Requested diagnostic duration: "+QByteArray::number(primminer::gpu_monitor_sustained_seconds)+" s\n")&&
                output.contains("Diagnostic hash cap: "+QByteArray::number(primminer::gpu_monitor_sustained_hashes)+"\n")&&
                output.contains("Host enqueue time:")&&output.contains("Blocking read + kernel wait time:")&&
                output.contains("Telemetry samples:")&&output.contains("Highest sampled GPU temperature:")&&
                (output.contains("Stop reason: Duration reached")||output.contains("Stop reason: Fixed diagnostic hash cap reached"));
            status->setText(ok?"Monitored diagnostic completed. Refreshing local GPU inventory…":
                cancelled?"Monitored test cancelled. No result accepted.":timedOut?"Monitored test timed out. No result accepted.":
                "Monitored test blocked or stopped. No successful result accepted.");
            if(!ok)live->setText("No completed monitored result.");
            // Put the accepted summary before the detailed samples for easier review.
            const auto summaryStart=output.indexOf("Monitored offline GPU test:");
            if(ok&&summaryStart>=0){
                report->setPlainText(QString::fromUtf8(output.mid(summaryStart))+"\n"+inventoryText+"\n\n"+QString::fromUtf8(output.left(summaryStart)));
            }else report->setPlainText(inventoryText+"\n\n"+QString::fromUtf8(output));
            if(ok){
                refreshIndex=gpuEntry->currentIndex();
                populateEntries({},-1);
                mode=Mode::Refresh;
                // Reset process result state, not the diagnostic report, chart or controls.
                failed=false;overflow=false;cancelled=false;timedOut=false;output.clear();
                updateControls();
                return true;
            }
            gpuEntry->clear();
        }else if(mode==Mode::TargetSearch){
            ok=baseOk&&output.contains("Offline target search passed; every expected candidate matched and was CPU-verified.")&&
                output.contains("Verified digests: 68\n")&&output.contains("Target preflight flags: 51\n")&&
                output.contains("Completed target nonces: 8192\n")&&
                output.contains("Expected and CPU-verified candidates: 26\n")&&output.contains("Bounded offline sample only");
            status->setText(ok?"Offline target search passed. Rediscover before another test.":
                cancelled?"Target search cancelled. No result accepted.":timedOut?"Target search timed out. No result accepted.":
                "Target search blocked or failed. No result accepted.");
            report->setPlainText(QString::fromUtf8(output)+"\n"+inventoryText);
            gpuEntry->clear();
        }else if(wasBenchmark){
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
            ok=baseOk&&output.contains("OpenCL GPU entries:")&&output.contains(primminer::gpu_inventory_notice);
            inventoryText=ok?QString::fromUtf8(output):QString();
            if(ok)inventoryText.replace("\r\n","\n");
            const auto names=completeEntries(inventoryText);
            populateEntries(names,names.isEmpty()?-1:0);
            status->setText(ok?(names.isEmpty()?"Local GPU query completed. No complete GPU entries available for testing.":
                "Local GPU query completed. Select an entry for sensors or an explicit offline diagnostic."):
                "GPU query unavailable, failed or timed out. CPU operation is unaffected.");
            report->setPlainText(ok?inventoryText:QStringLiteral("No reliable GPU inventory result. You may retry manually."));
        }
        benchmarking=false;checking=false;updateControls();
        if(wasBenchmark&&workChanged)workChanged();
        if(smokeDone){auto callback=std::move(smokeDone);callback(ok);}
        return false;
    }
    void refreshInventory(){
        if(!checking||mode!=Mode::Refresh||query->state()!=QProcess::NotRunning)return;
        if(cancelled||!QFileInfo::exists(cliPath())){done(false);return;}
        query->setProgram(cliPath());
        query->setArguments({"gpu-inventory"});
        query->setWorkingDirectory(QCoreApplication::applicationDirPath());
        timeout.start(10000);query->start();
    }
    void begin(Mode requested){
        const bool benchmark=requested==Mode::Benchmark||isMonitored(requested)||requested==Mode::TargetSearch;
        if(checking||otherActive||query->state()!=QProcess::NotRunning||!QFileInfo::exists(cliPath()))return;
        if(benchmark){
            if(gpuEntry->currentIndex()<0||(canWork&&!canWork()))return;
            const auto selected=gpuEntry->currentText();
            const auto message=requested==Mode::Sustained?QString("Run the separate 60-second offline diagnostic on %1? It stops at 60 measured seconds or %2 verified synthetic digests, whichever comes first. The selected intensity and up to %3 CPU verification workers are used; the short-test duration and cap do not apply. Every digest is verified. Exact NVIDIA temperature matching below 75 C is required throughout; missing readings or the cutoff stop further batches; this is not a hardware safety guarantee. CPU temperature is advisory only, not a workload guard. Monitor your computer and cancel if it becomes unstable. No network, payout, rewards or continuous mining. An in-flight driver call may extend elapsed time.").arg(selected).arg(primminer::gpu_monitor_sustained_hashes).arg(verificationWorkers->currentData().toInt()):requested==Mode::TargetSearch?QString("Run a fixed offline target search on %1? The GPU checks 68 digest fixtures, 51 target flags and 8,192 fixed synthetic nonces. All 26 expected candidates must match and be CPU-verified. Exact NVIDIA temperature matching below 75 C is required between batches. No pool, wallet, rewards or sustained mining.").arg(selected):requested==Mode::Monitored?QString("Run a monitored offline test on %1 for up to %2 measured seconds or %4 verified digests, whichever comes first? High intensity adapts batches up to 4096 digests. Only an exactly matched NVIDIA temperature sensor can authorize work. Stops at 75 C or a missing reading between batches; this is not a hardware safety guarantee. Every synthetic digest is CPU-verified using up to %3 workers. CPU temperature is not a workload guard; the optional CPU monitor is advisory. No network or rewards.").arg(selected).arg(duration->value()).arg(verificationWorkers->currentData().toInt()).arg(diagnosticBudget->currentData().toUInt()):QString("Run a short offline test on %1? The test first verifies 68 fixed digests, "
                "then measures at most 4096 synthetic hashes in eight bounded batches. Every digest is compared "
                "with the CPU reference. No share, wallet or pool connection. Temperature guarding is not enabled for this short benchmark; cancel if your computer becomes unstable.").arg(selected);
            QMessageBox confirmation(QMessageBox::Question,"Confirm local GPU benchmark",message,
                QMessageBox::Yes|QMessageBox::No,this);
            confirmation.setTextFormat(Qt::PlainText);confirmation.setDefaultButton(QMessageBox::No);
            if(confirmation.exec()!=QMessageBox::Yes)return;
            if(checking||otherActive||(canWork&&!canWork())||gpuEntry->currentIndex()<0)return;
        }
        failed=false;overflow=false;cancelled=false;timedOut=false;output.clear();
        checking=true;benchmarking=benchmark;mode=requested;live->setText("");sampleOffset=0;
        chart->reset(requested==Mode::Sustained?double(primminer::gpu_monitor_sustained_seconds):duration->value());
        const int index=gpuEntry->currentData().toInt();
        if(requested==Mode::Inventory){gpuEntry->clear();report->clear();inventoryText.clear();}
        else if(index<1){checking=false;benchmarking=false;updateControls();return;}
        status->setText(requested==Mode::Sustained?"Checking thermal guard and running 60-second offline diagnostic…":requested==Mode::TargetSearch?"Checking GPU thermal guard and searching fixed target fixture…":requested==Mode::Monitored?"Checking thermal guard and running monitored offline test…":requested==Mode::Telemetry?"Querying read-only GPU telemetry…":benchmark?"Running bounded GPU benchmark and CPU verification…":"Querying local OpenCL driver…");
        updateControls();
        if(benchmark&&workChanged)workChanged();
        query->setProgram(cliPath());
        if(isMonitored(requested))query->setArguments(monitoredArguments(index,requested));
        else if(requested==Mode::TargetSearch)query->setArguments({"gpu-target-fixture",QString::number(index)});
        else if(requested==Mode::Telemetry)query->setArguments({"gpu-telemetry",QString::number(index)});
        else query->setArguments(benchmark?QStringList{"gpu-benchmark",QString::number(index)}:QStringList{"gpu-inventory"});
        query->setWorkingDirectory(QCoreApplication::applicationDirPath());
        // Fixed outer watchdog includes setup, bounded work, and process cleanup.
        timeout.start(requested==Mode::Sustained?100000:(requested==Mode::Monitored||requested==Mode::TargetSearch)?45000:benchmark?30000:10000);query->start();
    }
    bool repeatMonitoredSmoke(){
        // Synthetic completions through the real UI state transitions. No kernel, sensor,
        // pool, or process launch. The existing smoke check below still exercises the CLI.
        const auto fixture=[](const QStringList& names){
            QString listing=QString("OpenCL GPU entries: %1\n").arg(names.size())+
                QString::fromLatin1(primminer::gpu_inventory_notice)+"\n";
            for(int i=0;i<names.size();++i)listing+=QString("%1. %2\n").arg(i+1).arg(names[i]);
            return listing;
        };
        const auto original=fixture({"Fixture A"});
        const QByteArray summary="Monitored offline GPU test: Fixture A\n"
            "Monitored offline test completed; all digests matched CPU reference.\n"
            "Verified digests: 68\nVerified monitored rate: 100 H/s\nLargest batch: 128\n"
            "CPU verification rate: 100 H/s\nEffective CPU verification workers: 4\n"
            "Diagnostic hash cap: 1048576\nBounded offline sample only\n";
        auto select=[&](const QString& listing){
            inventoryText=listing;populateEntries(completeEntries(listing),0);updateControls();
        };
        auto simulatedStart=[&](Mode requested,const QByteArray& result){
            mode=requested;checking=true;benchmarking=true;
            failed=false;overflow=false;cancelled=false;timedOut=false;
            output=result;live->setText("GPU sample: fixture");updateControls();
        };
        auto finishTest=[&](bool clean){
            simulatedStart(Mode::Monitored,summary);return done(clean);
        };
        auto finishRefresh=[&](const QString& listing,bool clean){
            output=listing.toUtf8();return done(clean);
        };
        select(original);
        // Real click handlers, both bounds, editable value, and busy-state locking.
        duration->setValue(5);
        if(!durationDown->isEnabled()||!durationUp->isEnabled())return false;
        durationDown->click();
        if(duration->value()!=4)return false;
        durationUp->click();
        if(duration->value()!=5)return false;
        for(int n=5;n<10;++n){
            durationUp->click();if(duration->value()!=n+1)return false;
        }
        durationUp->click();
        if(duration->value()!=10||durationUp->isEnabled()||!durationDown->isEnabled())return false;
        for(int n=10;n>1;--n){
            durationDown->click();if(duration->value()!=n-1)return false;
        }
        durationDown->click();
        if(duration->value()!=1||durationDown->isEnabled()||!durationUp->isEnabled())return false;
        durationUp->click();
        if(duration->value()!=2||!durationDown->isEnabled())return false;
        for(int run=0;run<20;++run){
            const int workers=run%2?8:4;
            const unsigned budget=run%2?primminer::gpu_monitor_extended_hashes:primminer::gpu_monitor_standard_hashes;
            verificationWorkers->setCurrentIndex(verificationWorkers->findData(workers));
            diagnosticBudget->setCurrentIndex(diagnosticBudget->findData(budget));
            const int requestedDuration=run%2?10:5;
            while(duration->value()<requestedDuration){
                const int before=duration->value();durationUp->click();
                if(duration->value()!=before+1)return false;
            }
            while(duration->value()>requestedDuration){
                const int before=duration->value();durationDown->click();
                if(duration->value()!=before-1)return false;
            }
            intensity->setCurrentIndex(2);
            const QStringList expected{"gpu-monitored-test","1",QString::number(duration->value()),"3",
                QString::number(workers),QString::number(budget)};
            if(!monitored->isEnabled()||monitoredArguments(gpuEntry->currentData().toInt())!=expected||
               !finishTest(true)||!checking||!benchmarking||mode!=Mode::Refresh||
               monitored->isEnabled()||cancel->isEnabled()||diagnosticBudget->isEnabled()||
               duration->isEnabled()||durationDown->isEnabled()||durationUp->isEnabled())return false;
            durationDown->click();durationUp->click();
            if(duration->value()!=requestedDuration)return false;
            const auto prior=report->toPlainText();
            if(finishRefresh(original,true)||checking||benchmarking||!monitored->isEnabled()||
               !diagnosticBudget->isEnabled()||!duration->isEnabled()||!durationDown->isEnabled()||
               durationUp->isEnabled()!=(requestedDuration<10)||gpuEntry->currentData().toInt()!=1||
               report->toPlainText()!=prior||live->text()!="GPU sample: fixture"||
               monitoredArguments(gpuEntry->currentData().toInt())!=expected)return false;
        }
        // The sustained request is separate from the editable short-test settings.
        duration->setValue(5);
        verificationWorkers->setCurrentIndex(verificationWorkers->findData(8));
        diagnosticBudget->setCurrentIndex(0);intensity->setCurrentIndex(2);
        const QStringList longArgs{"gpu-monitored-60","1","3","8","--confirm-local-gpu"};
        if(!sustained->isEnabled()||monitoredArguments(1,Mode::Sustained)!=longArgs)return false;
        QByteArray longReport=summary;
        longReport.replace("Diagnostic hash cap: 1048576","Diagnostic hash cap: 134217728");
        longReport+="Requested diagnostic duration: 60 s\nHost enqueue time: 0.1 s\n"
            "Blocking read + kernel wait time: 1.0 s\nTelemetry samples: 241\n"
            "Highest sampled GPU temperature: 40 C\nStop reason: Duration reached\n";
        chart->reset(60);
        for(int i=0;i<=240;++i)chart->record(double(i)/4.0,100,40);
        if(chart->sampleCount()!=241)return false;
        simulatedStart(Mode::Sustained,longReport);
        if(sustained->isEnabled()||monitored->isEnabled()||!cancel->isEnabled()||duration->isEnabled())return false;
        if(!done(true)||mode!=Mode::Refresh||!checking||sustained->isEnabled()||cancel->isEnabled())return false;
        if(finishRefresh(original,true)||!sustained->isEnabled()||chart->sampleCount()!=241||
           duration->value()!=5||diagnosticBudget->currentData().toUInt()!=primminer::gpu_monitor_standard_hashes)return false;
        // Refuse short-profile output, cancellation, timeout, and failure for the 60-second test.
        simulatedStart(Mode::Sustained,summary);
        if(done(true)||checking||benchmarking||sustained->isEnabled())return false;
        select(original);simulatedStart(Mode::Sustained,longReport);
        cancelBenchmark();
        if(!cancelled||done(true)||checking||benchmarking||sustained->isEnabled())return false;
        select(original);simulatedStart(Mode::Sustained,longReport);timedOut=true;
        if(done(true)||checking||benchmarking||sustained->isEnabled())return false;
        select(original);
        chart->reset(5);
        // A changed or ambiguous listing cannot silently select an ordinal.
        if(!finishTest(true)||finishRefresh(fixture({"Fixture B"}),true)||
           gpuEntry->currentIndex()!=-1||monitored->isEnabled()||!gpuEntry->isEnabled())return false;
        gpuEntry->setCurrentIndex(0);
        if(!monitored->isEnabled())return false;
        const auto duplicate=fixture({"Fixture A","Fixture A"});
        select(duplicate);
        if(!finishTest(true)||finishRefresh(duplicate,true)||gpuEntry->currentIndex()!=-1||
           monitored->isEnabled())return false;
        select(original);
        if(!finishTest(true)||finishRefresh("OpenCL query incomplete\n"+original,true)||
           monitored->isEnabled()||!discover->isEnabled())return false;
        select(original);
        if(!finishTest(true)||finishRefresh(original,false)||monitored->isEnabled()||checking||benchmarking)return false;
        select(original);
        if(!finishTest(true))return false;
        cancelBenchmark(); // close requested while refresh is still queued
        if(checking||benchmarking||monitored->isEnabled()||!discover->isEnabled())return false;
        select(original);
        if(finishTest(false)||checking||benchmarking||monitored->isEnabled())return false;
        // Leave the initial, empty UI ready for the real inventory smoke check.
        inventoryText.clear();populateEntries({},-1);report->clear();live->clear();
        duration->setValue(5);intensity->setCurrentIndex(0);verificationWorkers->setCurrentIndex(0);
        diagnosticBudget->setCurrentIndex(0);mode=Mode::Inventory;updateControls();
        return discover->isEnabled()&&!monitored->isEnabled()&&query->state()==QProcess::NotRunning;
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
        auto* cpuThermalRow=new QHBoxLayout;
        cpuThermalStatus=new QLabel("CPU temperature: Unavailable (monitor not started)");
        cpuThermalStatus->setTextFormat(Qt::PlainText);cpuThermalStatus->setWordWrap(true);
        cpuThermalRow->addWidget(cpuThermalStatus,1);
        cpuThermalToggle=new QPushButton("Start CPU monitor");cpuThermalToggle->setEnabled(QFileInfo::exists(cliPath()));
        cpuThermalToggle->setToolTip("Opt-in advisory sensor polling. May affect benchmark measurements. No automatic CPU throttling.");
        cpuThermalDetails=new QPushButton("CPU sensor details");cpuThermalDetails->setEnabled(false);
        cpuThermalRow->addWidget(cpuThermalToggle);cpuThermalRow->addWidget(cpuThermalDetails);cl->addLayout(cpuThermalRow);
        auto* limitation=new QLabel("CPU load is host-wide. CPU thermal readings depend on the platform/provider; advisory only. CPU fan and clock data are unavailable.");
        limitation->setWordWrap(true);limitation->setObjectName("muted");cl->addWidget(limitation);
        layout->addWidget(cpu);
        auto* row=new QHBoxLayout;auto* gpuTitle=new QLabel("GPU compute devices");gpuTitle->setObjectName("section");
        row->addWidget(gpuTitle);row->addStretch();discover=new QPushButton("Discover local GPUs");discover->setObjectName("primary");
        row->addWidget(discover);layout->addLayout(row);
        auto* controls=new QHBoxLayout;controls->addWidget(new QLabel("GPU entry"));
        gpuEntry=new QComboBox;gpuEntry->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);controls->addWidget(gpuEntry,1);
        gpuTest=new QPushButton("Run GPU benchmark");gpuTest->setObjectName("primary");controls->addWidget(gpuTest);
        cancel=new QPushButton("Cancel GPU test");controls->addWidget(cancel);layout->addLayout(controls);
        auto* guardRow=new QHBoxLayout;
        telemetry=new QPushButton("Read GPU sensors");guardRow->addWidget(telemetry);
        guardRow->addWidget(new QLabel("Short duration (s)"));
        // Use ordinary push buttons instead of tiny platform/style-dependent spin-box arrows.
        // Keep the editable numeric input and its existing 1–10 second safety bound.
        durationDown=new QPushButton("−");durationUp=new QPushButton("+");
        durationDown->setAccessibleName("Decrease diagnostic duration");
        durationUp->setAccessibleName("Increase diagnostic duration");
        durationDown->setToolTip("Decrease by one second (minimum 1 s)");
        durationUp->setToolTip("Increase by one second (maximum 10 s)");
        for(auto* button:{durationDown,durationUp}){
            button->setFixedWidth(42);
            button->setStyleSheet("QPushButton { padding: 6px 8px; }");
        }
        duration=new QSpinBox;duration->setRange(1,10);duration->setValue(5);
        duration->setButtonSymbols(QAbstractSpinBox::NoButtons);duration->setAlignment(Qt::AlignCenter);
        duration->setMinimumWidth(60);duration->setToolTip("Type 1–10 seconds or use the minus and plus buttons.");
        guardRow->addWidget(durationDown);guardRow->addWidget(duration);guardRow->addWidget(durationUp);
        guardRow->addWidget(new QLabel("Intensity"));intensity=new QComboBox;intensity->addItem("Low",1);intensity->addItem("Medium",2);intensity->addItem("High",3);intensity->setToolTip("Low: 128 with 10 ms pause. Medium: 256 with 5 ms pause. High: adaptive 512–4096 with no pause. Not a GPU utilization target.");guardRow->addWidget(intensity);
        layout->addLayout(guardRow);
        auto* verifyRow=new QHBoxLayout;
        verifyRow->addWidget(new QLabel("CPU verification workers"));
        verificationWorkers=new QComboBox;verificationWorkers->addItem("1 (serial)",1);verificationWorkers->addItem("2",2);verificationWorkers->addItem("4",4);verificationWorkers->addItem("8",8);
        verificationWorkers->setToolTip("Every digest is verified. Actual count is capped by reported logical processors. CPU temperature is not a workload guard; the optional CPU monitor is advisory.");
        verifyRow->addWidget(verificationWorkers);
        verifyRow->addWidget(new QLabel("Hash cap"));
        diagnosticBudget=new QComboBox;
        diagnosticBudget->addItem("Standard (1,048,576)",primminer::gpu_monitor_standard_hashes);
        diagnosticBudget->addItem("Extended (4,194,304)",primminer::gpu_monitor_extended_hashes);
        diagnosticBudget->setToolTip("Maximum verified digests; ends at the duration or cap, whichever occurs first. CPU temperature is not a workload guard; the optional CPU monitor is advisory. Start with Standard.");
        verifyRow->addWidget(diagnosticBudget,1);
        monitored=new QPushButton("Run monitored test");monitored->setObjectName("primary");verifyRow->addWidget(monitored);layout->addLayout(verifyRow);
        auto* searchRow=new QHBoxLayout;
        searchRow->addWidget(new QLabel("Separate offline diagnostics"));
        searchRow->addStretch();
        sustained=new QPushButton("Run 60-second test");sustained->setObjectName("primary");
        sustained->setToolTip("Explicit fixed 60-second / 134,217,728-digest test. Uses current intensity and verification workers, not the short duration or hash cap.");
        searchRow->addWidget(sustained);
        targetSearch=new QPushButton("Run GPU target search");targetSearch->setObjectName("primary");searchRow->addWidget(targetSearch);layout->addLayout(searchRow);
        live=new QLabel;live->setTextFormat(Qt::PlainText);live->setWordWrap(true);live->setObjectName("muted");layout->addWidget(live);
        chart=new GpuSampleChart;layout->addWidget(chart);
        status=new QLabel("Not queried. Discover local GPU entries before testing.");
        status->setWordWrap(true);status->setObjectName("muted");layout->addWidget(status);
        report=new QPlainTextEdit;report->setReadOnly(true);
        report->setPlaceholderText("Discover local GPUs, then select one for a bounded offline benchmark.");
        report->setMinimumHeight(120);layout->addWidget(report,1);
        cpuThermalQuery=new QProcess(this);cpuTimeout.setSingleShot(true);
        connect(cpuThermalToggle,&QPushButton::clicked,this,[this]{toggleCpuThermal();});
        connect(cpuThermalDetails,&QPushButton::clicked,this,[this]{showCpuThermal();});
        connect(&cpuPoll,&QTimer::timeout,this,[this]{sampleCpuThermal();});
        connect(&cpuTimeout,&QTimer::timeout,this,[this]{cpuThermalFailed=true;cpuThermalQuery->kill();});
        connect(cpuThermalQuery,&QProcess::readyReadStandardOutput,this,[this]{drainCpuThermal();});
        connect(cpuThermalQuery,&QProcess::readyReadStandardError,this,[this]{cpuThermalQuery->readAllStandardError();});
        connect(cpuThermalQuery,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus state){
            drainCpuThermal();finishCpuThermal(code==0&&state==QProcess::NormalExit);
        });
        connect(cpuThermalQuery,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){
            if(e==QProcess::FailedToStart){cpuThermalFailed=true;finishCpuThermal(false);}
        });
        query=new QProcess(this);timeout.setSingleShot(true);updateControls();
        if(!discover->isEnabled())status->setText("Local inspection helper not packaged for this platform.");
        connect(gpuEntry,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int){updateControls();});
        connect(durationDown,&QPushButton::clicked,this,[this]{if(durationDown->isEnabled())duration->stepDown();});
        connect(durationUp,&QPushButton::clicked,this,[this]{if(durationUp->isEnabled())duration->stepUp();});
        connect(duration,qOverload<int>(&QSpinBox::valueChanged),this,[this](int){updateControls();});
        connect(discover,&QPushButton::clicked,this,[this]{begin(Mode::Inventory);});
        connect(gpuTest,&QPushButton::clicked,this,[this]{begin(Mode::Benchmark);});
        connect(telemetry,&QPushButton::clicked,this,[this]{begin(Mode::Telemetry);});
        connect(monitored,&QPushButton::clicked,this,[this]{begin(Mode::Monitored);});
        connect(sustained,&QPushButton::clicked,this,[this]{begin(Mode::Sustained);});
        connect(targetSearch,&QPushButton::clicked,this,[this]{begin(Mode::TargetSearch);});
        connect(cancel,&QPushButton::clicked,this,[this]{cancelBenchmark();});
        connect(&timeout,&QTimer::timeout,this,[this]{timedOut=true;failed=true;query->kill();updateControls();});
        connect(query,&QProcess::readyReadStandardOutput,this,[this]{drain();});
        connect(query,&QProcess::readyReadStandardError,this,[this]{query->readAllStandardError();});
        connect(query,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus s){
            drain();output.replace("\r\n","\n");
            if(done(code==0&&s==QProcess::NormalExit))
                QTimer::singleShot(0,this,[this]{refreshInventory();});
        });
        connect(query,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){
            if(e==QProcess::FailedToStart){failed=true;done(false);}
        });
    }
    ~HardwarePage()override{
        cpuMonitoring=false;cpuPoll.stop();cpuTimeout.stop();QObject::disconnect(cpuThermalQuery,nullptr,this,nullptr);
        if(cpuThermalQuery->state()!=QProcess::NotRunning){cpuThermalQuery->kill();cpuThermalQuery->waitForFinished(2000);}
        timeout.stop();QObject::disconnect(query,nullptr,this,nullptr);
        if(query->state()!=QProcess::NotRunning){query->kill();query->waitForFinished(2000);}
    }
    bool benchmarkActive()const{return benchmarking;}
    void setOtherWorkActive(bool active){otherActive=active;updateControls();}
    void configureWorkGuards(std::function<bool()> can,std::function<void()> changed){canWork=std::move(can);workChanged=std::move(changed);}
    void cancelBenchmark(){
        if(!benchmarking||cancelled||timedOut)return;
        cancelled=true;
        // A window-close request may arrive before the queued inventory refresh starts.
        if(mode==Mode::Refresh&&query->state()==QProcess::NotRunning){done(false);return;}
        query->kill();updateControls();
    }
    void setCpuLoad(std::optional<double> percent){
        cpuStatus->setText(percent?QString("Host CPU load: %1%").arg(*percent,0,'f',1):QString("Host CPU load: unavailable / sampling"));
    }
    void smokeCheck(std::function<void(bool)> finished){
        // Exercise the real parser without launching any GPU workload.
        if(thermalHeader("CPU temperature: 52.0 C (highest reported physical sensor)\nCPU thermal source: Fixture\nSystem thermal state: Unavailable\nCPU thermal sensor entries: 1\nAdvisory read-only telemetry; no freshness or thermal safety guarantee.\n").size()!=3||
           !thermalHeader("CPU temperature: 999.0 C (highest reported physical sensor)\nCPU thermal source: Fixture\nSystem thermal state: Unavailable\nCPU thermal sensor entries: 1\nAdvisory read-only telemetry; no freshness or thermal safety guarantee.\n").isEmpty()||
           cpuMonitoring||cpuThermalDetails->isEnabled()||
           completeEntries("OpenCL GPU entries: 2\n1. Fixture A\n2. Fixture B\n").size()!=2||
           !completeEntries("OpenCL query incomplete\nOpenCL GPU entries: 1\n1. Fixture\n").isEmpty()||
           !completeEntries("OpenCL GPU entries: 2\n1. Fixture\n").isEmpty()||
           !completeEntries("OpenCL GPU entries: 1\n2. Fixture\n").isEmpty()||
           query->state()!=QProcess::NotRunning||!discover->isEnabled()||gpuTest->isEnabled()||
           telemetry->isEnabled()||monitored->isEnabled()||sustained->isEnabled()||targetSearch->isEnabled()||verificationWorkers->currentData().toInt()!=1||
           verificationWorkers->count()!=4||verificationWorkers->findData(8)<0||
           diagnosticBudget->count()!=2||diagnosticBudget->currentData().toUInt()!=primminer::gpu_monitor_standard_hashes||
           diagnosticBudget->findData(primminer::gpu_monitor_extended_hashes)<0||cancel->isEnabled()||!report->toPlainText().isEmpty()){
            finished(false);return;
        }
        if(!repeatMonitoredSmoke()){finished(false);return;}
        smokeDone=std::move(finished);discover->click();
    }
};
