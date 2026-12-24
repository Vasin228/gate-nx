#pragma once
namespace gatenx::craft::cancel {
enum class Escape {None,ClosePanel,SwallowHeld,ReturnTitle};
class EscapeLatch {
    bool latched_=false;
public:
    Escape update(bool held,bool open,bool pressed){
        if(!held){
            latched_=false;
            // WM_KEYDOWN and WM_KEYUP can both be delivered before one Office frame.
            // An already released tap still cancels the open recipe, but must not latch.
            return open&&pressed?Escape::ClosePanel:Escape::None;
        }
        if(latched_&&!pressed)return Escape::SwallowHeld;
        latched_=open;
        return open?Escape::ClosePanel:Escape::ReturnTitle;
    }
};
}
