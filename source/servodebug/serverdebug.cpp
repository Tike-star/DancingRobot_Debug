#include "serverdebug.h"
#include "ui_serverdebug.h"

#include "source/servodebug/Graph/graphscene.h"

#include <QGraphicsView>
#include <QPushButton>
#include <QGridLayout>
#include <QInputDialog>
#include <QMessageBox>
#include <QWidget>
#include <QVariantMap>
#include <QTextStream>
#include <QDebug>
#include <QUndoCommand>

//移动关键帧命令
class CmdKeyFrameMove : public QUndoCommand {
public:
    CmdKeyFrameMove(ServerDebug *p,int oldTime,int newTime):m_p(p),m_oldTime(oldTime),m_newTime(newTime){setText("Move KeyFrame");}
    void redo() override {m_p->s_keyFrameMove(m_oldTime,m_newTime);}    //发送真正的移动信号
    void undo() override {m_p->s_keyFrameMove(m_newTime,m_oldTime);}    //反向移动
private:
    ServerDebug *m_p;
    int m_oldTime,m_newTime;
};

//修改关键帧数据命令
class CmdKeyFrameModify : public QUndoCommand {
public:
    CmdKeyFrameModify(ServerDebug *p, int servo, int time, int oldVal, int newVal)
        : m_p(p), m_servo(servo), m_time(time), m_oldVal(oldVal), m_newVal(newVal) {
        setText("Modify KeyFrame");
    }
    void redo() override { m_p->s_keyFrameModify(m_servo, m_time, m_newVal); }
    void undo() override { m_p->s_keyFrameModify(m_servo, m_time, m_oldVal); }
private:
    ServerDebug *m_p;
    int m_servo, m_time, m_oldVal, m_newVal;
};

//插入关键帧命令
class CmdInsertKeyFrame : public QUndoCommand {
public:
    CmdInsertKeyFrame(ServerDebug *p, int time) : m_p(p), m_time(time) {
        setText("Insert KeyFrame");
    }
    void redo() override { m_p->s_insertKeyFrame(m_time); }
    void undo() override { m_p->s_keyFrameDelete(m_time); } // 撤销插入就是删除
private:
    ServerDebug *m_p;
    int m_time;
};

//删除关键帧命令
class CmdKeyFrameDelete : public QUndoCommand {
public:
    CmdKeyFrameDelete(ServerDebug *p, int time, const QMap<int, int>& savedData)
        : m_p(p), m_time(time), m_savedData(savedData) {
        setText("Delete KeyFrame");
    }
    void redo() override { m_p->s_keyFrameDelete(m_time); }
    void undo() override {
        // 先插入帧
        m_p->s_insertKeyFrame(m_time);
        //  恢复每个舵机的数据
        // 注意：由于信号可能是异步处理，这里假设KeyFrameWidget处理较快。
        // 如果是严格的异步，可能需要更复杂的逻辑，但在该项目中通常是直接调用。
        QMapIterator<int, int> i(m_savedData);
        while (i.hasNext()) {
            i.next();
            m_p->s_keyFrameModify(i.key(), m_time, i.value());
        }
    }
private:
    ServerDebug *m_p;
    int m_time;
    QMap<int, int> m_savedData; // 保存 <ServoID, Position>
};

ServerDebug::ServerDebug(QVariantMap param, QWidget *parent) :
    QDockWidget(parent), paramMap(param), ui(new Ui::ServerDebug)
{
    ui->setupUi(this);
    toolsState = false;
    zhScene = NULL;
    intSpace =  1;
    servoType = Digital_UBT12HB;
    if(paramMap["isInterpolateTimeSet"].toBool()){
        timeSpace = paramMap["interpolateTime"].toInt();
    }else{
        timeSpace = DEFAULT_INTERPPLATE_TIME;
    }
    initScene();
    controlTools();
    setWindowTitle(QObject::tr("数据预览"));
}

ServerDebug::~ServerDebug()
{
    delete ui;
}

void ServerDebug::setParam(QVariantMap param)
{
    paramMap = param;
    if(paramMap["isInterpolateTimeSet"].toBool()){
        timeSpace = paramMap["interpolateTime"].toInt();
    }
}

void ServerDebug::refreshSlot(ACInfoMap info)
{
    if(zhACInfoMap.size() != info.size()){
         initGraphScene();
    }
    zhACInfoMap.clear();
    zhACInfoMap = info;
    refreshInterpInfor();

    for(int i : zhACInfoMap.keys())
    {
        //zhScene->setItemName(i, zhACInfoMap[i].name);
        zhScene->setKeyFrameData(i,&(zhACInfoMap[i].keyPoint),zhACInfoMap[i].name);   //keyFrame
        if(zhACInfoMap[i].keyPoint.size()>=3)
        {
            zhScene->setInterpFrameData(zhACInfoMap[i].id,&(zhACInfoMap[i].InterPoint));//interp data
        }
        else
        {
            PointList tempPoint;
            tempPoint.clear();
            zhScene->setInterpFrameData(zhACInfoMap[i].id,&tempPoint);
        }
    }
}

void ServerDebug::undo() { m_undoStack->undo(); }
void ServerDebug::redo() { m_undoStack->redo(); }

void ServerDebug::onSceneKeyFrameMove(int time,int newTime)
{
    m_undoStack->push(new CmdKeyFrameMove(this,time,newTime));
}

void ServerDebug::onSceneKeyFrameModify(int servo, int time, int newData)
{
    // 需要从当前数据中获取旧值，用于撤销
    int oldVal = newData;
    // 查找旧值
    if(zhACInfoMap.contains(servo)) {
        for(const auto& pt : zhACInfoMap[servo].keyPoint) {
            if(pt.x == time) {
                oldVal = pt.y;
                break;
            }
        }
    }
    // 只有值改变了才压入栈
    if(oldVal != newData) {
        m_undoStack->push(new CmdKeyFrameModify(this, servo, time, oldVal, newData));
    }
}

void ServerDebug::onSceneInsertKeyFrame(int time)
{
    m_undoStack->push(new CmdInsertKeyFrame(this, time));
}

void ServerDebug::onSceneKeyFrameDelete(int time)
{
    // 删除前保存当前时间点的所有舵机数据
    QMap<int, int> savedData;
    for(int id : zhACInfoMap.keys()) {
        for(const auto& pt : zhACInfoMap[id].keyPoint) {
            if(pt.x == time) {
                savedData.insert(id, (int)pt.y);
                break;
            }
        }
    }
    m_undoStack->push(new CmdKeyFrameDelete(this, time, savedData));
}

void ServerDebug::refreshInterpInfor()
{
    for(int i : zhACInfoMap.keys()){
        spline.Clear();
        int size = zhACInfoMap[i].keyPoint.size();
        for(int j=0; j<size; j++){
            spline.AddSamplePoint(zhACInfoMap[i].keyPoint[j].x, zhACInfoMap[i].keyPoint[j].y);
            spline.Calculation();
        }
        if(size>0){
            size = (int)(zhACInfoMap[i].keyPoint[size-1].x/timeSpace);
        }
        double y;
        for(int j=0; j<size; j++)
        {
            spline.GetCal_S(j*timeSpace,y);
            Point pointTemp;
            pointTemp.x = j*timeSpace;
            pointTemp.y = y;
            zhACInfoMap[i].InterPoint.push_back(pointTemp);
        }
    }
}

void ServerDebug::saveFileSlot(QString abcsvName, QString abbinName)
{
    saveKeyPoint(abcsvName);
    saveMiniAction(abbinName);
}

void ServerDebug::saveKeyPoint(QString abfileName)
{
    QFile saveFile(abfileName);
    if(!saveFile.open(QIODevice::WriteOnly)){
        groupWarning(QObject::tr("file fail to open!"));
        return ;
    }
    QTextStream csvStream(&saveFile);
    csvStream.setIntegerBase(10);
    int key_0 = zhACInfoMap.keys().at(0);
    int frameNum = zhACInfoMap[key_0].keyPoint.size();
    qDebug()<<"frame num:"<<frameNum;
    if(frameNum == 0){
        groupWarning(QObject::tr("frame num is zero!"));
        return ;
    }

    csvStream << "time";
    for(int i : zhACInfoMap.keys()){
        QString temp;
        temp = temp.setNum(i,10);
        temp.append("-"+zhACInfoMap[i].name);
        csvStream << "," << temp;
    }
    csvStream << "\r\n";
    for(int i=0; i<frameNum; i++) {
        csvStream << zhACInfoMap[key_0].keyPoint[i].x;
        for(int j : zhACInfoMap.keys()) {
            csvStream << "," << zhACInfoMap[j].keyPoint[i].y;
        }
        csvStream<< "\r\n";
    }
    qDebug()<<"write over";
    saveFile.flush();
    saveFile.close();
}

void ServerDebug::saveMiniAction(QString abfileName)
{
    QFile saveFile(abfileName);
    if(!saveFile.open(QIODevice::WriteOnly)){
        groupWarning(QObject::tr("file fail to open!"));
        return;
    }

    int servoNum = zhACInfoMap.size();
    int key_0 = zhACInfoMap.keys().at(0);
    int frameNum = zhACInfoMap[key_0].InterPoint.size();

    if(!frameNum) {
        groupWarning(QObject::tr("frame number is zero !"));
        saveFile.close();
        return ;
    }else if(!servoNum) {
        groupWarning(QObject::tr("servo number is zero !"));
        saveFile.close();
        return ;
    }

    QByteArray bWriteData;
    bWriteData.clear();

    for(int i=0; i<frameNum; i++){
        for(int j : zhACInfoMap.keys()){
            bWriteData.append((quint8)zhACInfoMap[j].id);
            bWriteData.append(quint16(zhACInfoMap[j].InterPoint[i].y)/0x100);
            bWriteData.append(quint16(zhACInfoMap[j].InterPoint[i].y)%0x100);
        }
    }
    saveFile.write(bWriteData, bWriteData.size());
    saveFile.close();
}

void ServerDebug::resizeEvent(QResizeEvent *event)
{
    event->accept();
    if(zhScene !=NULL){
        zhScene->rearrange();
    }
}

void ServerDebug::servoGoto(int time)
{
    bool tag = false;
    int kry_0 = zhACInfoMap.keys().at(0);
    for(int i=0; i< zhACInfoMap[kry_0].keyPoint.size(); i++){
        if(zhACInfoMap[kry_0].keyPoint[i].x == time){
            QVector<ServoInfo> posinfo;
            for(int j : zhACInfoMap.keys()){
                ServoInfo tempServo;
                tempServo.servoId = zhACInfoMap[j].id;
                tempServo.currentPos = (qint16)zhACInfoMap[j].keyPoint[i].y;
                posinfo.push_back(tempServo);
            }
            emit servoGotoSignal(posinfo);
            tag = true;
            break;
        }
    }
    if(!tag){
        groupWarning(QObject::tr("cannot find data, please refresh data!"));
    }
}

void ServerDebug::setServoTypeSlot(uchar type)
{
    servoType = type;
    controlButtonState();
}

void ServerDebug::initGraphScene()
{
    if(zhScene)
    {
        delete zhScene;
        zhScene = NULL;
        graphicsView->clearFocus();
    }
    zhScene = new GraphScene(this);
    graphicsView->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    graphicsView->setScene(zhScene);
    emit zhSceneCreated(zhScene);

    connect(zhScene, &GraphScene::keyFrameMove, this, &ServerDebug::onSceneKeyFrameMove);
    connect(zhScene, &GraphScene::keyFrameModify, this, &ServerDebug::onSceneKeyFrameModify);
    connect(zhScene, &GraphScene::insertKeyFrame, this, &ServerDebug::onSceneInsertKeyFrame);
    connect(zhScene, &GraphScene::keyFrameDelete, this, &ServerDebug::onSceneKeyFrameDelete);
}

void ServerDebug::requestButtonSlot()
{
    toolsState = false;
    initGraphScene();
    emit requestInformation();
}

void ServerDebug::enableAllButtonSlot()
{
    if(enableAllButton->text() == "EnableAllServo"){
        emit enableAllInformation();
        enableAllButton->setText("DisableAllServo");
    }else if(enableAllButton->text() == "DisableAllServo"){
        emit disenableAllInformation();
        enableAllButton->setText("EnableAllServo");
    }
}

void ServerDebug::enableSomeButtonSlot()
{
    emit enableSomeInfomation();
}


void ServerDebug::controlTools()
{
    if(paramMap["debugModel"].toInt() == MODEL_FILE){
        requestButton->setEnabled(false);
        enableAllButton->setEnabled(false);
        //enableSomeButton->setEnabled(false);
    }else{
        requestButton->setEnabled(!toolsState);
        enableAllButton->setEnabled(toolsState);
        enableSomeButton->setEnabled(toolsState);
    }
}

void ServerDebug::controlButtonState()
{
    if(servoType==Digital_UBT12HB)
    {
        toolsState = true;
        controlTools();
        requestButton->setEnabled(toolsState);
    }
}

void ServerDebug::initScene()
{
    graphicsView = new QGraphicsView(this);
    requestButton = new QPushButton("pingAllServo", this);
    enableAllButton = new QPushButton("EnableAllServo", this);
    enableSomeButton = new QPushButton("EnableSomeServo", this);

    QGridLayout* gridLayout = new QGridLayout(this);
    gridLayout->addWidget(graphicsView,0,0,4,3);
    gridLayout->addWidget(requestButton,4,0);
    gridLayout->addWidget(enableAllButton,4,1);
    gridLayout->addWidget(enableSomeButton,4,2);

    mainWidget = new QWidget(this);
    mainWidget->setLayout(gridLayout);
    setWidget(mainWidget);
    groupSignals();
}

void ServerDebug::groupWarning(QString str)
{
    QMessageBox::warning(this,tr("Wrong!"),str);
    return;
}

void ServerDebug::groupSignals()
{
    connect(requestButton,SIGNAL(clicked()),this,SLOT(requestButtonSlot()),Qt::UniqueConnection);
    connect(enableAllButton,SIGNAL(clicked()),this,SLOT(enableAllButtonSlot()),Qt::UniqueConnection);
    connect(enableSomeButton,SIGNAL(clicked()),this,SLOT(enableSomeButtonSlot()),Qt::UniqueConnection);
}

void ServerDebug::closeEvent(QCloseEvent *event)
{
    event->ignore();
    emit closed();
}
