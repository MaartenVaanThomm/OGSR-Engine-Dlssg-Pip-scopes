// UIDialogWnd.h: класс простого диалога, нужен для стандартного запуска
// разным менюшек путем вызова виртуальных Show() И Hide()
//////////////////////////////////////////////////////////////////////

#pragma once

#include "uiwindow.h"
class CDialogHolder;

class CUIDialogWnd : public CUIWindow
{
private:
    typedef CUIWindow inherited;
    CDialogHolder* m_pHolder;

protected:
    bool IR_process();
    //время прошлого клика мышки
    //для определения DoubleClick
    u32 m_dwLastClickTime;

public:
    bool m_bWorkInPause;
    bool m_bAllowMovement;
    bool m_bWeaponInspectPose;
    CUIDialogWnd();
    virtual ~CUIDialogWnd();

    virtual void Show();
    virtual void Hide();
    virtual void Update();
    using CUIWindow::Draw;
    void Draw() override;
    bool OnMouse(float x, float y, EUIMessages mouse_action) override;

    virtual bool IR_OnKeyboardPress(int dik);
    virtual bool IR_OnKeyboardRelease(int dik);
    virtual bool IR_OnMouseMove(int dx, int dy);
    virtual bool IR_OnMouseWheel(int direction);
    virtual bool IR_OnKeyboardHold(int dik);
    virtual bool OnKeyboard(int dik, EUIMessages keyboard_action);
    virtual bool OnKeyboardHold(int dik);

    CDialogHolder* GetHolder() { return m_pHolder; };
    void SetHolder(CDialogHolder* h) { m_pHolder = h; };
    virtual bool StopAnyMove() { return !m_bAllowMovement; }
    void SetAllowMovement(bool b) { m_bAllowMovement = b; }
    bool GetAllowMovement() const { return m_bAllowMovement; }
    void SetWeaponInspectPose(bool b) { m_bWeaponInspectPose = b; }
    bool UseWeaponInspectPose() const { return m_bWeaponInspectPose; }
    virtual bool NeedCursor() const { return true; }
    virtual bool WorkInPause() const { return m_bWorkInPause; }
    virtual bool Dispatch(int cmd, int param) { return true; }
};
