#include <graphics.h>
#include <stdio.h>
#include <conio.h>
int main(void)
{
    int gd = VGA, gm = VGAHI, i, e;
    initgraph(&gd, &gm, ".");
    settextstyle(TRIPLEX_FONT, HORIZ_DIR, 4);
    if ((e = graphresult()) != grOk) { closegraph(); printf("font: %s\n", grapherrormsg(e)); return 1; }
    for (i = 1; i <= 6; i++) {
        setcolor(i + 8);
        settextstyle(TRIPLEX_FONT, HORIZ_DIR, i);
        outtextxy(20, 10 + i * i * 9, "HELLO");
    }
    settextstyle(TRIPLEX_FONT, VERT_DIR, 4);
    settextjustify(LEFT_TEXT, BOTTOM_TEXT);
    setcolor(WHITE);
    outtextxy(500, 400, "HELLO");
    settextstyle(TRIPLEX_FONT, HORIZ_DIR, USER_CHAR_SIZE);
    setusercharsize(3, 1, 1, 2);
    settextjustify(CENTER_TEXT, CENTER_TEXT);
    setcolor(YELLOW);
    outtextxy(320, 440, "HELLO HELLO");
    printf("w=%d h=%d\n", textwidth("HELLO"), textheight("HELLO"));
    getch();
    closegraph();
    return 0;
}
