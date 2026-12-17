#include "pow.hpp"
#include "pilot_page.hpp"
#include <QtWidgets>
#include <QCloseEvent>
#include <QtConcurrent/QtConcurrentRun>
#include <QFutureWatcher>
#include <algorithm>
#include <cmath>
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
  if(data.empty()){p.setPen(fg);p.drawText(r,Qt::AlignCenter,"Run an offline CPU benchmark to view measured data.");return;}
  QPolygonF trace;for(size_t i=0;i<data.size();i++){double x=r.left()+r.width()*i/std::max<size_t>(1,data.size()-1);double y=r.bottom()-r.height()*data[i]/hi;trace<<QPointF(x,y);}
  p.setPen(Qt::NoPen);for(double x=r.left();x<=r.right();x+=5){double idx=(x-r.left())/r.width()*(trace.size()-1);int j=std::min(int(idx),int(trace.size())-1);int k=std::min(j+1,int(trace.size())-1);double y=trace[j].y()+(trace[k].y()-trace[j].y())*(idx-j);for(double yy=y;yy<r.bottom();yy+=5){QColor dot=copper;dot.setAlphaF(std::clamp(0.45*(1-(yy-y)/std::max(1.0,r.bottom()-y)),.03,.45));p.setBrush(dot);p.drawEllipse(QPointF(x,yy),1,1);}}
  p.setBrush(Qt::NoBrush);p.setPen(QPen(copper,1.7));p.drawPolyline(trace);p.setPen(Qt::NoPen);p.setBrush(light?copper:QColor("#ffddba"));for(const auto& pt:trace)p.drawEllipse(pt,2,2);
 }
};
class Window final : public QWidget {
 QLabel *rate,*average,*state,*systemRate;QPushButton* run;Chart* chart;QStackedWidget* pages;QTabBar* nav;PilotPage* pilotPage;QFutureWatcher<zeev::Benchmark> watcher;bool light=false;bool smokeTest=false;
 static QLabel* label(const QString& s,const char* role=nullptr){auto* l=new QLabel(s);if(role)l->setObjectName(role);l->setWordWrap(true);return l;}
 static QFrame* panel(){auto* f=new QFrame;f->setObjectName("panel");return f;}
 QFrame* info(const QString& title,const QString& value,QLabel** out=nullptr){auto* f=panel();auto* l=new QVBoxLayout(f);l->setContentsMargins(20,16,20,16);l->addWidget(label(title,"section"));auto* v=label(value,"value");l->addWidget(v);if(out)*out=v;return f;}
 void style(){const QString bg=light?"#f7f4f0":"#171615",fg=light?"#25211e":"#f4eee8",muted=light?"#716960":"#a9a09a",border=light?"#e1d8d0":"#3a332e",pane=light?"#ffffff":"#211e1c",accent=light?"#ab6b48":"#b88360";
 setStyleSheet(QString("QWidget {background:%1;color:%2;font-family:'Segoe UI','Helvetica Neue','Sans Serif';font-size:14px;} QLabel {background:transparent;} QLabel#muted {color:%3;font-size:12px;} QLabel#wordmark {font-size:30px;font-weight:600;} QLabel#publisher {font-size:12px;color:%3;} QLabel#hero {font-size:38px;font-weight:400;} QLabel#rate {font-size:52px;font-weight:600;} QLabel#section {font-size:17px;font-weight:600;} QLabel#value {font-size:17px;} QFrame#panel {background:%5;border:1px solid %4;border-radius:15px;} QFrame#panel QWidget {background:transparent;} QPushButton {background:%5;border:1px solid %4;border-radius:9px;padding:10px 22px;} QPushButton:hover {border-color:%6;} QPushButton#primary {background:%6;color:#161311;font-weight:600;} QPushButton:disabled {color:%3;} QTabBar::tab {background:transparent;padding:12px 19px;color:%3;} QTabBar::tab:selected {color:%2;border-bottom:2px solid %6;} QComboBox,QLineEdit,QSpinBox,QDoubleSpinBox,QPlainTextEdit {background:%5;border:1px solid %4;padding:6px;} ").arg(bg,fg,muted,border,pane,accent));
 chart->setLight(false);}
 QWidget* simplePage(const QString& heading,const QString& body){auto* w=new QWidget;auto* l=new QVBoxLayout(w);l->setContentsMargins(24,30,24,30);l->addWidget(label(heading,"hero"));l->addWidget(label(body,"muted"));l->addStretch();return w;}
public:
 explicit Window(bool smoke=false,bool pilotSmoke=false):smokeTest(smoke){setWindowTitle("PrimMiner — Development 0.4.1-alpha");resize(1240,760);setMinimumSize(900,600);
 auto* root=new QVBoxLayout(this);root->setContentsMargins(38,24,38,20);root->setSpacing(20);
 auto* header=new QHBoxLayout;auto* brand=new QVBoxLayout;brand->setSpacing(1);brand->addWidget(label("PrimMiner","wordmark"));brand->addWidget(label("by BlockPrim","publisher"));header->addLayout(brand);header->addStretch();nav=new QTabBar;for(auto t:{"Mining","Hardware","Pools","Wallet","Settings"})nav->addTab(t);nav->setExpanding(false);header->addWidget(nav);header->addStretch();state=label("● Offline mode","muted");header->addWidget(state);root->addLayout(header);
 pages=new QStackedWidget;root->addWidget(pages,1);auto* mining=new QWidget;auto* ml=new QVBoxLayout(mining);ml->setContentsMargins(0,0,0,0);ml->setSpacing(15);ml->addWidget(label("MINING DASHBOARD","muted"));ml->addWidget(label("ZEEV benchmark","hero"));ml->addWidget(label("DEVELOPMENT BUILD  •  BENCHMARK AND EXPLICIT TESTNET DIAGNOSTICS","muted"));
 auto* body=new QHBoxLayout;auto* left=new QVBoxLayout;auto* numbers=new QHBoxLayout;auto* mainMetric=new QVBoxLayout;rate=label("— H/s","rate");mainMetric->addWidget(rate);mainMetric->addWidget(label("MEASURED CPU HASHRATE","muted"));numbers->addLayout(mainMetric,3);for(auto t:{"Accepted shares","Rejected shares","Acceptance rate"}){auto* m=new QVBoxLayout;m->addWidget(label(t,"muted"));m->addWidget(label("—","value"));numbers->addLayout(m,1);}left->addLayout(numbers);auto* f=panel();auto* cl=new QVBoxLayout(f);cl->setContentsMargins(20,15,20,15);auto* ch=new QHBoxLayout;ch->addWidget(label("Hashrate  ·  Benchmark samples","section"));ch->addStretch();average=label("Average —","muted");ch->addWidget(average);cl->addLayout(ch);chart=new Chart;cl->addWidget(chart,1);left->addWidget(f,1);body->addLayout(left,3);
 auto* right=new QVBoxLayout;right->addWidget(info("System","CPU  ·  Not measured\nGPU  ·  Not enabled",&systemRate));right->addWidget(info("Pool","Not connected\nPilot in Pools tab"));right->addWidget(info("Rewards","— ZEEV\nOffline work earns no coins"));right->addStretch();body->addLayout(right,1);ml->addLayout(body,1);
 auto* controls=new QHBoxLayout;controls->addStretch();run=new QPushButton("Run CPU benchmark");run->setObjectName("primary");controls->addWidget(run);auto* live=new QPushButton("Continuous mining — unavailable");live->setEnabled(false);controls->addWidget(live);controls->addStretch();ml->addLayout(controls);pages->addWidget(mining);
 pages->addWidget(simplePage("Hardware",QString("Detected CPU architecture: %1\nLogical threads reported: %2\nCPU reference benchmark available. CUDA, OpenCL, Metal and ASIC integrations are not yet implemented.").arg(QSysInfo::currentCpuArchitecture()).arg(QThread::idealThreadCount())));
 pilotPage=new PilotPage;auto* pilotScroll=new QScrollArea;pilotScroll->setWidgetResizable(true);pilotScroll->setFrameShape(QFrame::NoFrame);pilotScroll->setWidget(pilotPage);pages->addWidget(pilotScroll);
 pages->addWidget(simplePage("Wallet","A public testnet payout address can be entered in Pools for an explicit pilot. PrimMiner is not a wallet and does not store or need private keys."));
 auto* settings=simplePage("Settings","PrimMiner by BlockPrim");auto* sl=qobject_cast<QVBoxLayout*>(settings->layout());sl->insertWidget(2,label("PrimMiner Community Edition  ·  Free","section"));sl->insertWidget(3,label("Copper Dark included. All mining functionality is free; no developer mining fees or subscriptions.","muted"));sl->insertWidget(4,label("Heritage Collection  ·  $4.95 USD","section"));sl->insertWidget(5,label("One purchase for the entire nostalgic interface library, available by direct download. Theme import and the storefront are planned.","muted"));pages->addWidget(settings);
 auto* footer=new QHBoxLayout;footer->addWidget(label("PrimMiner 0.4.1-alpha","muted"));footer->addStretch();footer->addWidget(label("Testnet diagnostics only   |   No wallet keys stored   |   Zero developer fees","muted"));root->addLayout(footer);
 connect(nav,&QTabBar::currentChanged,pages,&QStackedWidget::setCurrentIndex);
 connect(run,&QPushButton::clicked,this,[this]{run->setEnabled(false);run->setText("Benchmark running…");state->setText("● Local benchmark");watcher.setFuture(QtConcurrent::run([]{return zeev::benchmark();}));});
 connect(&watcher,&QFutureWatcher<zeev::Benchmark>::finished,this,[this]{bool ok=false;try{auto b=watcher.result();ok=b.hashes>0&&std::isfinite(b.hashes_per_second)&&b.hashes_per_second>0&&!b.samples.empty();QString s=QString::number(b.hashes_per_second/1000,'f',1)+" kH/s";rate->setText(s);average->setText("Average "+s);systemRate->setText("CPU  ·  "+s+"\nGPU  ·  Not enabled");chart->setSamples(std::move(b.samples));state->setText("● Offline mode");}catch(...){state->setText("Benchmark failed");}run->setText("Run CPU benchmark");run->setEnabled(true);if(smokeTest)QTimer::singleShot(0,this,[ok]{QCoreApplication::exit(ok?0:1);});});style();if(smokeTest){QTimer::singleShot(0,run,&QPushButton::click);QTimer::singleShot(30000,this,[]{QCoreApplication::exit(2);});}if(pilotSmoke){QTimer::singleShot(0,this,[this]{QCoreApplication::exit(pilotPage->smokeCheck()?0:1);});}}
 // Internal CI screenshot only: capture the actual shown Qt widget after a
 // genuine offline reference benchmark, then the real testnet Pools panel.
 void captureScreens(const QString& outputDir){
  resize(1440,900);
  if(!QDir().mkpath(outputDir)){QCoreApplication::exit(3);return;}
  connect(&watcher,&QFutureWatcher<zeev::Benchmark>::finished,this,[this,outputDir]{
   QTimer::singleShot(150,this,[this,outputDir]{
    if(state->text()!="● Offline mode"||rate->text().startsWith("—")){
     QCoreApplication::exit(4);return;
    }
    if(!grab().save(QDir(outputDir).filePath("PrimMiner-0.4.1-alpha-Mining-Dashboard.png"))){
     QCoreApplication::exit(5);return;
    }
    nav->setCurrentIndex(2);
    QTimer::singleShot(150,this,[this,outputDir]{
     if(pages->currentIndex()!=2||pilotPage->busy()){QCoreApplication::exit(6);return;}
     const bool saved=grab().save(QDir(outputDir).filePath("PrimMiner-0.4.1-alpha-Pools.png"));
     QCoreApplication::exit(saved?0:7);
    });
   });
  });
  QTimer::singleShot(150,run,&QPushButton::click);
  QTimer::singleShot(40000,this,[]{QCoreApplication::exit(8);});
 }

protected:
 void closeEvent(QCloseEvent* event)override{if(pilotPage->busy()){QMessageBox::information(this,"Diagnostic running","Wait for the bounded diagnostic response before closing to avoid an ambiguous submission.");event->ignore();}else QWidget::closeEvent(event);}
};
int main(int argc,char** argv){
 QApplication app(argc,argv);
 QApplication::setApplicationName("PrimMiner");QApplication::setOrganizationName("BlockPrim");QApplication::setApplicationVersion("0.4.1-alpha");
 const auto args=app.arguments();int capture=args.indexOf("--capture-screenshots");
 if(capture>=0){
#ifdef Q_OS_WIN
  // Some offscreen Windows QPA runs don't discover desktop fonts. Register
  // the actual Segoe UI files for capture only; the app design is unchanged.
  const QDir fonts(QDir(qEnvironmentVariable("WINDIR","C:/Windows")).filePath("Fonts"));
  for(const auto& name:{"segoeui.ttf","segoeuib.ttf","seguisb.ttf","seguiemj.ttf","arial.ttf"})
   if(QFileInfo::exists(fonts.filePath(name)))QFontDatabase::addApplicationFont(fonts.filePath(name));
#endif
  QFont f("Segoe UI",12);app.setFont(f);
  QFontMetrics fm(f);
  if(!fm.inFont(QChar('A'))||!fm.inFont(QChar('0')))return 9;
 }
 Window w(args.contains("--smoke-test"),args.contains("--testnet-ui-smoke-test"));w.show();
 if(capture>=0){if(capture+1>=args.size())return 3;w.captureScreens(args.at(capture+1));}
 return app.exec();
}
