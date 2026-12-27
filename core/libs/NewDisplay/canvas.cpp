#include "canvas.h"
#include "FT812.h"

cCanvas::cCanvas(strControlProperties* properties)
  : cDisplayControl(controlIdCanvas, 1)
{
    if (properties != nullptr)
    {
        setStyle(properties->style);
        setData(properties->data);
    }
}

void cCanvas::update()
{
    if (data != nullptr && data->draw != nullptr)
    {
        API_SAVE_CONTEXT();
        data->draw(data->view);
        API_RESTORE_CONTEXT();
    }
}
