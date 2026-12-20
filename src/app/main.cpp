#include "pow.hpp"
#include "pilot_page.hpp"
#include "hardware_page.hpp"
#include <QtWidgets>
#include <QCloseEvent>
#include <QtConcurrent/QtConcurrentRun>
#include <QFutureWatcher>
#include <algorithm>
#include <cmath>
#include <memory>
#include <thread>
#include <QElapsedTimer>
class Chart final : public QWidget {
 std::vector<double> data;bool light=false;
public:
 explicit Chart(QWidget* p=nullptr):QWidget(p){setMinimumHeight(220);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);}
 void setSamples(std::vector<double> v){data=std::move(v);update();}
 void setLight(bool v){light=v;update();}
protected:
 void paintEvent(QPaintEvent*)override{
  QPainter p(this);p.setRenderHint(QPainter::Antialiasing);const QColor fg=light?QColor("#262220"):QColor("#f4eee8"),muted=light?QColor("#746b65"):QColor("#a49a92"),copper=light?QColor("#a9633d"):QColor("#d99c72");
  QRectF r(64,18,width()-88,height()-54);if(r.width()<20||r.height()<20)return;
  p.setFont(QFont("Sans Serif",9));double hi=data.empty()?1:std::max(1.0,*std::max_element(data.begin(),data.end())*1.12);
  for(int i=0;i<=4;i++){double y=r.bottom()-i*r.height()/4;QColor g=muted;g.setAlpha(35);p.setPen(g);p.drawLine(QPointF(r.left(),y),QPointF(r.right(),y));p.setPen(muted);p.drawText(QRectF(0,y-9,56,18),Qt::AlignRight|Qt::AlignVCenter,data.empty()?QStringLiteral("—"):QString::number(hi*i/4000,'f',0));}
  p.setPen(muted);p.drawText(QRectF(r.left(),r.bottom()+10,r.width(),20),Qt::AlignLeft,"First sample");p.drawText(QRectF(r.left(),r.bottom()+10,r.width(),20),Qt::AlignRight,"Last sample");p.drawText(2,10,"kH/s");
  if(data.empty()){p.setPen(fg);p.drawText(r,Qt::AlignCenter,"Start an offline CPU test to view measured data.");return;}
  QPolygonF trace;for(size_t i=0;i<data.size();i++){double x=r.left()+r.width()*i/std::max<size_t>(1,data.size()-1);double y=r.bottom()-r.height()*data[i]/hi;trace<<QPointF(x,y);}
  p.setPen(Qt::NoPen);for(double x=r.left();x<=r.right();x+=5){double idx=(x-r.left())/r.width()*(trace.size()-1);int j=std::min(int(idx),int(trace.size())-1);int k=std::min(j+1,int(trace.size())-1);double y=trace[j].y()+(trace[k].y()-trace[j].y())*(idx-j);for(double yy=y;yy<r.bottom();yy+=5){QColor dot=copper;dot.setAlphaF(std::clamp(0.45*(1-(yy-y)/std::max(1.0,r.bottom()-y)),.03,.45));p.setBrush(dot);p.drawEllipse(QPointF(x,yy),1,1);}}
  p.setBrush(Qt::NoBrush);p.setPen(QPen(copper,1.7));p.drawPolyline(trace);p.setPen(Qt::NoPen);p.setBrush(light?copper:QColor("#ffddba"));for(const auto& pt:trace)p.drawEllipse(pt,2,2);
 }
};
class Window final : public QWidget {
 QLabel *rate,*average,*state,*systemRate;QPushButton* run;Chart* chart;QStackedWidget* pages;PilotPage* pilotPage;QFutureWatcher<zeev::Benchmark> watcher;bool light=false;bool smokeTest=false;
 QPushButton *startCpu,*stopCpu; QSpinBox *workerCount,*duration;
 QLabel* sessionDetails;
 QFutureWatcher<zeev::CpuSessionResult> sessionWatcher;
 QTimer refreshTimer; QElapsedTimer elapsed;
 std::shared_ptr<zeev::CpuSessionControl> activeSession;
 std::vector<double> sessionSamples;
 std::uint32_t lastHashes=0; qint64 lastMs=0;
 bool benchmarkActive=false,closeAfterWork=false,sessionSmoke=false,smokeStopIssued=false;
 HardwarePage* hardwarePage; QLabel* cpuLoad;
 QTimer hardwareTimer; std::optional<primminer::CpuTicks> lastCpu;
 void sampleHardware(){
    auto current=primminer::read_cpu_ticks();
    auto percent=current&&lastCpu?primminer::cpu_busy_percent(*lastCpu,*current):std::nullopt;
    lastCpu=current;
    cpuLoad->setText(percent?QString("Host CPU load: %1%").arg(*percent,0,'f',1):QString("Host CPU load: —"));
    hardwarePage->setCpuLoad(percent);
 }

 static QString displayRate(double value){return QString::number(value/1000,'f',1)+" kH/s";}
 bool cpuBusy() const {return benchmarkActive||bool(activeSession);}
 bool localBusy() const {return cpuBusy()||hardwarePage->benchmarkActive();}
 void refreshControls(){
  const bool idle=!localBusy()&&!pilotPage->busy();
  pilotPage->setLocalCpuActive(localBusy());
  hardwarePage->setOtherWorkActive(cpuBusy()||pilotPage->busy());
  startCpu->setEnabled(idle);run->setEnabled(idle);
  workerCount->setEnabled(idle);duration->setEnabled(idle);
  stopCpu->setEnabled(activeSession&&!activeSession->stop_requested.load());
 }
 void requestStop(){
  if(!activeSession)return;
  activeSession->stop_requested.store(true);
  state->setText("● Stopping CPU test");refreshControls();
 }
 void beginSession(){
  if(localBusy()||pilotPage->busy())return;
  activeSession=std::make_shared<zeev::CpuSessionControl>();
  auto control=activeSession;const auto workers=unsigned(workerCount->value()),seconds=unsigned(duration->value());
  lastHashes=0;lastMs=0;sessionSamples.clear();chart->setSamples({});
  rate->setText("— H/s");average->setText("Average —");
  sessionDetails->setText("0 hashes  ·  Starting…");
  systemRate->setText("CPU  ·  Starting…\nGPU  ·  Offline tests in Hardware");
  state->setText("● Offline CPU test");elapsed.start();
  pilotPage->setLocalCpuActive(true);refreshControls();
  sessionWatcher.setFuture(QtConcurrent::run([control,workers,seconds]{
   return zeev::run_cpu_session(*control,workers,seconds);
  }));
 }
 void sampleSession(){
  if(!activeSession)return;
  const auto hashes=activeSession->hashes.load();const auto ms=elapsed.elapsed();
  if(ms>lastMs){
   const double speed=1000.0*(hashes-lastHashes)/(ms-lastMs);
   if(ms>=100){
    const auto s=displayRate(speed);rate->setText(s);
    systemRate->setText("CPU  ·  "+s+"\nGPU  ·  Offline tests in Hardware");
    average->setText("Average "+displayRate(1000.0*hashes/ms));
    sessionSamples.push_back(speed);
    if(sessionSamples.size()>60)sessionSamples.erase(sessionSamples.begin());
    chart->setSamples(sessionSamples);
   }
   lastMs=ms;lastHashes=hashes;
  }
  sessionDetails->setText(QString("%1 hashes  ·  %2 workers  ·  %3 s")
   .arg(QLocale().toString(qulonglong(hashes))).arg(activeSession->workers.load()).arg(ms/1000.0,0,'f',1));
  if(sessionSmoke&&hashes>0&&!smokeStopIssued){smokeStopIssued=true;stopCpu->click();}
 }
 void finishSession(){
  bool ok=false;
  try{
   const auto result=sessionWatcher.result();
   const auto s=displayRate(result.hashes/result.elapsed_seconds);
   rate->setText(s);average->setText("Average "+s);
   systemRate->setText("CPU  ·  "+s+" average\nGPU  ·  Offline tests in Hardware");
   const auto reason=result.end==zeev::SessionEnd::Stopped?QString("Stopped"):
    result.end==zeev::SessionEnd::Deadline?QString("Time limit reached"):QString("Hash limit reached");
   sessionDetails->setText(QString("%1 hashes  ·  %2 workers  ·  %3 s  ·  %4")
      .arg(QLocale().toString(qulonglong(result.hashes))).arg(result.workers)
      .arg(result.elapsed_seconds,0,'f',1).arg(reason));
   if(sessionSamples.empty())chart->setSamples({result.hashes/result.elapsed_seconds});
   state->setText("● Offline mode");
   ok=smokeStopIssued&&result.end==zeev::SessionEnd::Stopped&&result.hashes>0&&result.workers>=1&&
       result.workers<=unsigned(workerCount->value())&&std::isfinite(result.elapsed_seconds)&&result.elapsed_seconds>0;
  }catch(...){state->setText("CPU test failed");sessionDetails->setText("CPU test failed; no result available.");}
  activeSession.reset();pilotPage->setLocalCpuActive(false);refreshControls();
  if(sessionSmoke)QTimer::singleShot(0,this,[this,ok]{QCoreApplication::exit(ok&&startCpu->isEnabled()&&!stopCpu->isEnabled()?0:1);});
  if(closeAfterWork)QTimer::singleShot(0,this,[this]{close();});
 }

 static QLabel* label(const QString& s,const char* role=nullptr){auto* l=new QLabel(s);if(role)l->setObjectName(role);l->setWordWrap(true);return l;}
 static QFrame* panel(){auto* f=new QFrame;f->setObjectName("panel");return f;}
 QFrame* info(const QString& title,const QString& value,QLabel** out=nullptr){auto* f=panel();auto* l=new QVBoxLayout(f);l->setContentsMargins(20,16,20,16);l->addWidget(label(title,"section"));auto* v=label(value,"value");l->addWidget(v);if(out)*out=v;return f;}
 void style(){const QString bg=light?"#f7f4f0":"#171615",fg=light?"#25211e":"#f4eee8",muted=light?"#716960":"#a9a09a",border=light?"#e1d8d0":"#3a332e",pane=light?"#ffffff":"#211e1c",accent=light?"#ab6b48":"#b88360";
 setStyleSheet(QString("QWidget {background:%1;color:%2;font-family:'Segoe UI','Helvetica Neue','Sans Serif';font-size:14px;} QLabel {background:transparent;} QLabel#muted {color:%3;font-size:12px;} QLabel#wordmark {font-size:30px;font-weight:600;} QLabel#publisher {font-size:12px;color:%3;} QLabel#hero {font-size:38px;font-weight:400;} QLabel#rate {font-size:52px;font-weight:600;} QLabel#section {font-size:17px;font-weight:600;} QLabel#value {font-size:17px;} QFrame#panel {background:%5;border:1px solid %4;border-radius:15px;} QFrame#panel QWidget {background:transparent;} QPushButton {background:%5;border:1px solid %4;border-radius:9px;padding:10px 22px;} QPushButton:hover {border-color:%6;} QPushButton#primary {background:%6;color:#161311;font-weight:600;} QPushButton:disabled {color:%3;} QTabBar::tab {background:transparent;padding:12px 19px;color:%3;} QTabBar::tab:selected {color:%2;border-bottom:2px solid %6;} QComboBox,QLineEdit,QSpinBox,QDoubleSpinBox,QPlainTextEdit {background:%5;border:1px solid %4;padding:6px;} ").arg(bg,fg,muted,border,pane,accent));
 chart->setLight(false);}
 QWidget* simplePage(const QString& heading,const QString& body){auto* w=new QWidget;auto* l=new QVBoxLayout(w);l->setContentsMargins(24,30,24,30);l->addWidget(label(heading,"hero"));l->addWidget(label(body,"muted"));l->addStretch();return w;}
public:
 explicit Window(bool smoke=false,bool pilotSmoke=false,bool cpuSmoke=false,bool hardwareSmoke=false):smokeTest(smoke),sessionSmoke(cpuSmoke){setWindowTitle("PrimMiner — Development 0.4.13-alpha");resize(1280,800);setMinimumSize(950,680);
 auto* root=new QVBoxLayout(this);root->setContentsMargins(38,24,38,20);root->setSpacing(20);
 auto* header=new QHBoxLayout;auto* brand=new QVBoxLayout;brand->setSpacing(1);brand->addWidget(label("PrimMiner","wordmark"));brand->addWidget(label("by BlockPrim","publisher"));header->addLayout(brand);header->addStretch();auto* nav=new QTabBar;for(auto t:{"Mining","Hardware","Pools","Wallet","Settings"})nav->addTab(t);nav->setExpanding(false);header->addWidget(nav);header->addStretch();state=label("● Offline mode","muted");header->addWidget(state);root->addLayout(header);
 pages=new QStackedWidget;root->addWidget(pages,1);auto* mining=new QWidget;auto* ml=new QVBoxLayout(mining);ml->setContentsMargins(0,0,0,0);ml->setSpacing(15);ml->addWidget(label("MINING DASHBOARD","muted"));ml->addWidget(label("CPU mining lab","hero"));ml->addWidget(label("OFFLINE CPU WORKLOAD  •  NO SHARES OR REWARDS","muted"));
 auto* body=new QHBoxLayout;auto* left=new QVBoxLayout;auto* numbers=new QHBoxLayout;auto* mainMetric=new QVBoxLayout;rate=label("— H/s","rate");mainMetric->addWidget(rate);mainMetric->addWidget(label("MEASURED CPU HASHRATE","muted"));numbers->addLayout(mainMetric,3);for(auto t:{"Accepted shares","Rejected shares","Acceptance rate"}){auto* m=new QVBoxLayout;m->addWidget(label(t,"muted"));m->addWidget(label("—","value"));numbers->addLayout(m,1);}left->addLayout(numbers);auto* f=panel();auto* cl=new QVBoxLayout(f);cl->setContentsMargins(20,15,20,15);auto* ch=new QHBoxLayout;ch->addWidget(label("Hashrate  ·  Measured samples","section"));ch->addStretch();average=label("Average —","muted");ch->addWidget(average);cl->addLayout(ch);chart=new Chart;cl->addWidget(chart,1);left->addWidget(f,1);body->addLayout(left,3);
 auto* right=new QVBoxLayout;auto* systemPanel=info("System","CPU  ·  Not measured\nGPU  ·  Offline tests in Hardware",&systemRate);
 cpuLoad=label("Host CPU load: —","muted");systemPanel->layout()->addWidget(cpuLoad);right->addWidget(systemPanel);right->addWidget(info("Pool","Not connected\nPilot in Pools tab"));right->addWidget(info("Rewards","— ZEEV\nOffline work earns no coins"));right->addStretch();body->addLayout(right,1);ml->addLayout(body,1);
 auto* config=panel();auto* configLayout=new QVBoxLayout(config);configLayout->setContentsMargins(16,10,16,10);
 auto* controls=new QHBoxLayout;
 controls->addWidget(label("CPU workers","muted"));workerCount=new QSpinBox;
 workerCount->setRange(1,int(std::min(32u,std::max(1u,std::thread::hardware_concurrency()))));workerCount->setValue(1);controls->addWidget(workerCount);
 controls->addWidget(label("Duration","muted"));duration=new QSpinBox;duration->setRange(1,120);duration->setValue(30);duration->setSuffix(" s");controls->addWidget(duration);
 controls->addStretch();startCpu=new QPushButton("Start CPU test");startCpu->setObjectName("primary");controls->addWidget(startCpu);
 stopCpu=new QPushButton("Stop");stopCpu->setEnabled(false);controls->addWidget(stopCpu);
 run=new QPushButton("Quick benchmark");controls->addWidget(run);
 configLayout->addLayout(controls);
 auto* detailRow=new QHBoxLayout;sessionDetails=label("Ready  ·  25 million hash safety limit","muted");detailRow->addWidget(sessionDetails);
 detailRow->addStretch();detailRow->addWidget(label("Live mining unavailable","muted"));
 configLayout->addLayout(detailRow);ml->addWidget(config);pages->addWidget(mining);
 hardwarePage=new HardwarePage;pages->addWidget(hardwarePage);
 pilotPage=new PilotPage;auto* pilotScroll=new QScrollArea;pilotScroll->setWidgetResizable(true);pilotScroll->setFrameShape(QFrame::NoFrame);pilotScroll->setWidget(pilotPage);pages->addWidget(pilotScroll);
 hardwarePage->configureWorkGuards([this]{return !cpuBusy()&&!pilotPage->busy();},[this]{
  const bool active=hardwarePage->benchmarkActive();refreshControls();
  state->setText(active?"● Offline GPU benchmark":"● Offline mode");
  if(!active&&closeAfterWork)QTimer::singleShot(0,this,[this]{close();});
 });
 pages->addWidget(simplePage("Wallet","A public testnet payout address can be entered in Pools for an explicit pilot. PrimMiner is not a wallet and does not store or need private keys."));
 auto* settings=simplePage("Settings","PrimMiner by BlockPrim");auto* sl=qobject_cast<QVBoxLayout*>(settings->layout());sl->insertWidget(2,label("PrimMiner Community Edition  ·  Free","section"));sl->insertWidget(3,label("Copper Dark included. All mining functionality is free; no developer mining fees or subscriptions.","muted"));sl->insertWidget(4,label("Heritage Collection  ·  $4.95 USD","section"));sl->insertWidget(5,label("One purchase for the entire nostalgic interface library, available by direct download. Theme import and the storefront are planned.","muted"));pages->addWidget(settings);
 auto* footer=new QHBoxLayout;footer->addWidget(label("PrimMiner 0.4.13-alpha","muted"));footer->addStretch();footer->addWidget(label("Testnet diagnostics only   |   No wallet keys stored   |   Zero developer fees","muted"));root->addLayout(footer);
 connect(nav,&QTabBar::currentChanged,pages,&QStackedWidget::setCurrentIndex);
 connect(startCpu,&QPushButton::clicked,this,[this]{beginSession();});
 connect(stopCpu,&QPushButton::clicked,this,[this]{requestStop();});
 connect(&sessionWatcher,&QFutureWatcher<zeev::CpuSessionResult>::finished,this,[this]{finishSession();});
 connect(&refreshTimer,&QTimer::timeout,this,[this]{sampleSession();refreshControls();});refreshTimer.start(250);
 connect(run,&QPushButton::clicked,this,[this]{if(localBusy()||pilotPage->busy())return;
  benchmarkActive=true;pilotPage->setLocalCpuActive(true);refreshControls();run->setText("Benchmark running…");
  sessionDetails->setText("Quick benchmark  ·  12,000 hashes");state->setText("● Local benchmark");watcher.setFuture(QtConcurrent::run([]{return zeev::benchmark();}));});
 connect(&watcher,&QFutureWatcher<zeev::Benchmark>::finished,this,[this]{bool ok=false;try{auto b=watcher.result();ok=b.hashes>0&&std::isfinite(b.hashes_per_second)&&b.hashes_per_second>0&&!b.samples.empty();QString s=QString::number(b.hashes_per_second/1000,'f',1)+" kH/s";rate->setText(s);average->setText("Average "+s);systemRate->setText("CPU  ·  "+s+"\nGPU  ·  Offline tests in Hardware");chart->setSamples(std::move(b.samples));state->setText("● Offline mode");}catch(...){state->setText("Benchmark failed");}run->setText("Quick benchmark");benchmarkActive=false;pilotPage->setLocalCpuActive(false);refreshControls();if(closeAfterWork)QTimer::singleShot(0,this,[this]{close();});if(smokeTest)QTimer::singleShot(0,this,[ok]{QCoreApplication::exit(ok?0:1);});});style();refreshControls();
 connect(&hardwareTimer,&QTimer::timeout,this,[this]{sampleHardware();});sampleHardware();hardwareTimer.start(1000);
 if(hardwareSmoke){
    pages->setCurrentIndex(1);
    QTimer::singleShot(0,this,[this]{hardwarePage->smokeCheck([](bool ok){QCoreApplication::exit(ok?0:1);});});
    QTimer::singleShot(25000,this,[]{QCoreApplication::exit(2);});
 }
 if(sessionSmoke){
  duration->setValue(10);workerCount->setValue(std::min(2,workerCount->maximum()));
  QTimer::singleShot(0,this,[this]{if(!startCpu->isEnabled()||stopCpu->isEnabled()){QCoreApplication::exit(1);return;}startCpu->click();});
  QTimer::singleShot(30000,this,[this]{requestStop();QCoreApplication::exit(2);});
 }
 if(smokeTest){QTimer::singleShot(0,run,&QPushButton::click);QTimer::singleShot(30000,this,[]{QCoreApplication::exit(2);});}if(pilotSmoke){QTimer::singleShot(0,this,[this]{QCoreApplication::exit(pilotPage->smokeCheck()?0:1);});}}
 ~Window() override{
  if(activeSession)activeSession->stop_requested.store(true);
  sessionWatcher.waitForFinished();
  watcher.waitForFinished();
 }
protected:
 void closeEvent(QCloseEvent* event)override{if(pilotPage->busy()){QMessageBox::information(this,"Diagnostic running","Wait for the bounded diagnostic response before closing to avoid an ambiguous submission.");event->ignore();}else if(localBusy()){closeAfterWork=true;if(hardwarePage->benchmarkActive())hardwarePage->cancelBenchmark();else requestStop();event->ignore();}else QWidget::closeEvent(event);}
};
int main(int argc,char** argv){QApplication app(argc,argv);QApplication::setApplicationName("PrimMiner");QApplication::setOrganizationName("BlockPrim");QApplication::setApplicationVersion("0.4.13-alpha");Window w(app.arguments().contains("--smoke-test"),app.arguments().contains("--testnet-ui-smoke-test"),app.arguments().contains("--cpu-session-smoke-test"),app.arguments().contains("--hardware-ui-smoke-test"));w.show();return app.exec();}
