#include <graphics.h>
#include <stdio.h>
#include <stdlib.h>
#include <conio.h>
#include <alloc.h>

void scene(char *title)
{
    int mx = getmaxx(), my = getmaxy(), mc = getmaxcolor(), i;
    void far *img;
    unsigned sz;
    char buf[80];
    setcolor(mc);
    rectangle(0, 0, mx, my);
    for (i = 1; i <= mc && i < 16; i++) {
        setcolor(i);
        circle(mx / 4, my / 2, 5 + i * (my / 40));
    }
    setfillstyle(SOLID_FILL, mc > 1 ? 2 : 1);
    bar(mx / 2, 10, mx / 2 + 40, 40);
    sz = imagesize(mx / 2, 10, mx / 2 + 40, 40);
    img = farmalloc(sz);
    getimage(mx / 2, 10, mx / 2 + 40, 40, img);
    putimage(mx / 2 + 50, 10, img, COPY_PUT);
    putimage(mx / 2 + 20, 25, img, XOR_PUT);
    farfree(img);
    setviewport(mx / 2, my / 2, mx - 10, my - 10, 1);
    setcolor(mc);
    line(-50, -50, 400, 300);
    rectangle(5, 5, 60, 30);
    setviewport(0, 0, mx, my, 1);
    settextstyle(DEFAULT_FONT, VERT_DIR, 1);
    outtextxy(10, my - 10, "vertical");
    settextstyle(DEFAULT_FONT, HORIZ_DIR, 1);
    sprintf(buf, "%s %dx%d %d colors (%s)", title, mx + 1, my + 1, mc + 1, getmodename(getgraphmode()));
    outtextxy(20, my - 12, buf);
    setwritemode(XOR_PUT);
    line(0, my, mx, 0);
    line(0, my, mx, 0);
    setwritemode(COPY_PUT);
    getch();
}

int main(void)
{
    static struct { int drv, mode; char *name; } tests[] = {
        { CGA, CGAC1, "CGA C1" }, { CGA, CGAHI, "CGA HI" }, { EGA, EGAHI, "EGA HI" },
        { VGA, VGALO, "VGA LO" }, { MCGA, MCGAHI, "MCGA HI" } };
    int i, gd, gm, err;
    for (i = 0; i < 5; i++) {
        gd = tests[i].drv; gm = tests[i].mode;
        initgraph(&gd, &gm, "");
        if ((err = graphresult()) != grOk) { printf("%s: %s\n", tests[i].name, grapherrormsg(err)); continue; }
        scene(tests[i].name);
        closegraph();
    }
    gd = installuserdriver("SVGA256", NULL);
    gm = 0;
    initgraph(&gd, &gm, "");
    if ((err = graphresult()) != grOk) printf("256: %s\n", grapherrormsg(err));
    else {
        int x, y;
        for (y = 0; y < 16; y++) for (x = 0; x < 16; x++) { setfillstyle(SOLID_FILL, y * 16 + x); bar(x * 20, y * 12, x * 20 + 18, y * 12 + 10); }
        setcolor(15);
        outtextxy(4, 192, "mode 13h 256 colors");
        getch();
        closegraph();
    }
    /* active/visual pages on EGA */
    gd = EGA; gm = EGAHI;
    initgraph(&gd, &gm, "");
    setactivepage(1);
    setcolor(LIGHTGREEN);
    outtextxy(100, 100, "drawn on page 1");
    circle(320, 175, 100);
    setvisualpage(1);
    getch();
    closegraph();
    printf("done, error code now %d\n", graphresult());
    return 0;
}
