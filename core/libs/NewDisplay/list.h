#ifndef LIBS_NEWDISPLAY_LIST_H_
#define LIBS_NEWDISPLAY_LIST_H_

#include "displayControls.h"

#define LIST_LENGTH_MAX    50
#define BITMAP_ICON_OFFSET 5

typedef struct
{
    uint8_t useSpecialIcons = 0;
    int8_t iconPositionInList;
    uint8_t iconNum;

} special_icon_t;

// A selectTab value: the row is not selected, but holds something selected (a * at the right edge).
constexpr uint8_t kListRowStarred = 2;

struct strList
{
    int16_t start;
    uint16_t length;
    uint16_t linesCount;

    uint8_t* selectTab;
    uint8_t selectionActive;

    special_icon_t icon;

    uint16_t lineWidthMax = 0;
    uint16_t lineTextLenMax = 0;

    char** data;

    // Rows that show a small number at the right edge: numberedRows[n] is the row with n + 1.
    const uint16_t* numberedRows = nullptr;
    uint8_t numberedRowsCount = 0;

    const uint8_t* dimTab = nullptr; // rows drawn dim, like selectTab
};

//--------------------------------------------------------------------
//--------------------------------------------------------------------
//--------------------------------------------------------------------
class cList : public cDisplayControl
{
  public:
    cList(strControlProperties* properties = nullptr);
    virtual ~cList();

    virtual void update();

    virtual void setStyle(uint32_t style);
    virtual void setText(const char* text);
    virtual void setValue(int value);
    virtual void setColors(const uint32_t* colors);
    virtual void setData(void* data);

    uint16_t textStyle;

    strList* list;

    void drawRowMarks(uint16_t firstRow, uint16_t rowsCount, int16_t right, int16_t firstRowY);

    int16_t listPosition;

    uint16_t barPos;
    uint16_t textListPos;

    uint8_t disableBar;

    int8_t listAnimationStep = 0;

    uint32_t textScrollTime;
    uint32_t textScrollTimeStart;
    uint16_t textScrollItem;
};

#endif
