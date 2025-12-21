#ifndef SERVERDEBUG_H
#define SERVERDEBUG_H

#include "source/servodebug/SplineSample/myspline.h"
#include "source/globaldefine/mainStructure.h"
#include "source/globaldefine/upDefine.h"

#include <QDockWidget>
#include <vector>
#include <QCloseEvent>
#include <QVariantMap>
#include <QUndoStack>

using namespace std;

class QGraphicsView;
class QPushButton;
class GraphScene;
class MySpline;
class QWidget;

namespace Ui {
class ServerDebug;
}

class ServerDebug : public QDockWidget
{
    Q_OBJECT
    
public:
    explicit ServerDebug(QVariantMap param, QWidget *parent = 0);
    ~ServerDebug();
    void setParam(QVariantMap param);
    void closeEvent(QCloseEvent *event);
    void resizeEvent(QResizeEvent *event);

    QUndoStack* getUndoStack() const {return  m_undoStack;}
public slots:
    void refreshSlot(ACInfoMap info);
    void setServoTypeSlot(uchar type);
    void servoGoto(int time);
    void saveFileSlot(QString abcsvName,QString abbinName);
    void saveKeyPoint(QString abfileName);
    void saveMiniAction(QString abfileName);
    void undo();    //撤回函数类
    void redo();    //回撤函数类

private slots:
    void refreshInterpInfor();
    void controlTools();
    void requestButtonSlot();
    void enableAllButtonSlot();
    void enableSomeButtonSlot();

    void onSceneKeyFrameMove(int time,int newTime);
    void onSceneKeyFrameModify(int servo,int time,int newData);
    void onSceneKeyFrameDelete(int time);
    void onSceneInsertKeyFrame(int time);


signals:
    void requestInformation();
    void enableAllInformation();
    void disenableAllInformation();
    void enableSomeInfomation();
    void servoGotoSignal(QVector<ServoInfo> info);
    void zhSceneCreated(GraphScene* p);
    void closed();

    void s_keyFrameMove(int time, int newTime);
    void s_keyFrameModify(int servo, int time, int newData);
    void s_keyFrameDelete(int time);
    void s_insertKeyFrame(int time);
    
private:
    void initScene();
    void initGraphScene();
    void groupSignals();
    void controlButtonState();
    void groupWarning(QString str);

    MySpline spline;
    ACInfoMap zhACInfoMap;
    uchar servoType;
    QVariantMap paramMap;
    bool toolsState;

    quint8 timeSpace;
    int intSpace;

    QUndoStack *m_undoStack;

    //scene tools--ui
    QGraphicsView* graphicsView;
    GraphScene* zhScene;
    QPushButton* requestButton;
    QPushButton* enableAllButton;
    QPushButton* enableSomeButton;
    QWidget *mainWidget;

    Ui::ServerDebug *ui;

    // 友元类，允许 Command 访问私有信号
    friend class CmdKeyFrameMove;
    friend class CmdKeyFrameModify;
    friend class CmdKeyFrameDelete;
    friend class CmdInsertKeyFrame;
};

#endif // SERVERDEBUG_H
