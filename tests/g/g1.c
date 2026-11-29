#include <graphics.h>
#include <stdio.h>
#include <stdlib.h>
#include <conio.h>

int main(void)
{
    int gd = DETECT, gm, err, i, maxx, maxy;
    int poly[] = { 320, 150, 400, 300, 240, 300, 320, 150 };
    initgraph(&gd, &gm, "");
    err = graphresult();
    if (err != grOk) { printf("Graphics error: %s\n", grapherrormsg(err)); return 1; }
    maxx = getmaxx(); maxy = getmaxy();
    setcolor(WHITE);
    rectangle(0, 0, maxx, maxy);
    for (i = 0; i < 16; i++) {
        setfillstyle(SOLID_FILL, i);
        bar(10 + i * 38, 10, 40 + i * 38, 40);
    }
    for (i = 0; i < 12; i++) {
        setfillstyle(i, LIGHTGREEN);
        bar3d(10 + i * 52, 60, 50 + i * 52, 100, 6, 1);
    }
    setcolor(YELLOW);
    circle(100, 200, 50);
    setcolor(LIGHTRED);
    arc(100, 200, 0, 135, 60);
    setcolor(LIGHTCYAN);
    ellipse(240, 200, 0, 360, 60, 30);
    setfillstyle(HATCH_FILL, LIGHTBLUE);
    fillellipse(500, 200, 70, 40);
    setfillstyle(SOLID_FILL, RED);
    pieslice(100, 380, 30, 300, 60);
    setfillstyle(XHATCH_FILL, MAGENTA);
    sector(250, 380, 0, 270, 70, 40);
    setcolor(WHITE);
    setfillstyle(INTERLEAVE_FILL, CYAN);
    fillpoly(4, poly);
    setlinestyle(DASHED_LINE, 0, THICK_WIDTH);
    setcolor(LIGHTMAGENTA);
    line(420, 300, 630, 460);
    setlinestyle(SOLID_LINE, 0, NORM_WIDTH);
    setcolor(GREEN);
    circle(530, 380, 50);
    setfillstyle(SOLID_FILL, BROWN);
    floodfill(530, 380, GREEN);
    setcolor(WHITE);
    outtextxy(10, 460, "RetroC BGI: VGA 640x480 16 colors");
    settextstyle(DEFAULT_FONT, HORIZ_DIR, 2);
    settextjustify(CENTER_TEXT, CENTER_TEXT);
    outtextxy(maxx / 2, 130, "Turbo C graphics.h");
    getch();
    closegraph();
    printf("driver=%d mode=%d maxx=%d maxy=%d\n", gd, gm, maxx, maxy);
    return 0;
}
