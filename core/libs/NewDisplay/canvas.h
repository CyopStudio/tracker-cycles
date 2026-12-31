#ifndef LIBS_NEWDISPLAY_CANVAS_H_
#define LIBS_NEWDISPLAY_CANVAS_H_

#include "displayControls.h"

struct strCanvasData
{
    // Draws with the API_* calls, in coordinates of the whole screen.
    void (*draw)(const void* view);
    const void* view;
};

//--------------------------------------------------------------------
// A control that a screen draws by itself. The data is a strCanvasData.
class cCanvas : public cDisplayControl
{
  public:
    cCanvas(strControlProperties* properties);
    virtual ~cCanvas() {}

    virtual void update();

    virtual void setStyle(uint32_t style) { this->style = style; }
    virtual void setText(const char*) {}
    virtual void setValue(int) {}
    virtual void setColors(const uint32_t*) {}
    virtual void setData(void* data) { this->data = static_cast<const strCanvasData*>(data); }

  private:
    const strCanvasData* data = nullptr;
};

#endif
