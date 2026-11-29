/* BGI regression test: draw in several modes, print a framebuffer checksum per mode */
#include <graphics.h>
#include <stdio.h>
#include <alloc.h>

static unsigned long checksum(void)
{
    unsigned long h = 5381;
    int x, y, mx = getmaxx(), my = getmaxy();
    for (y = 0; y <= my; y++)
        for (x = 0; x <= mx; x++) { h = (h << 5) ^ (h >> 27) ^ getpixel(x, y); h *= 2654435761UL; }
    return h ^ (h >> 16);
}

static void scene(void)
{
    int mx = getmaxx(), my = getmaxy(), mc = getmaxcolor(), i;
    int tri[] = { 0, 0, 0, 0, 0, 0, 0, 0 };
    void far *img;
    tri[0] = mx / 2; tri[1] = my / 4; tri[2] = mx * 3 / 4; tri[3] = my / 2; tri[4] = mx / 2 + 10; tri[5] = my / 2 + 20;
    tri[6] = tri[0]; tri[7] = tri[1];
    setcolor(mc);
    rectangle(0, 0, mx, my);
    for (i = 0; i < 12; i++) { setfillstyle(i, (i % mc) + 1); bar(4 + i * (mx / 13), 4, (i + 1) * (mx / 13), my / 8); }
    setcolor(mc > 2 ? 2 : 1);
    circle(mx / 4, my / 2, my / 5);
    arc(mx / 4, my / 2, 45, 200, my / 4);
    setfillstyle(HATCH_FILL, mc);
    fillellipse(mx / 4, my / 2, mx / 12, my / 12);
    setfillstyle(SOLID_FILL, 1);
    pieslice(mx * 3 / 4, my * 3 / 4, 20, 290, my / 6);
    setfillstyle(XHATCH_FILL, mc);
    fillpoly(4, tri);
    setlinestyle(DOTTED_LINE, 0, THICK_WIDTH);
    line(0, my, mx, 0);
    setlinestyle(SOLID_LINE, 0, NORM_WIDTH);
    setcolor(mc);
    circle(mx / 2, my * 3 / 4, my / 10);
    setfillstyle(LTSLASH_FILL, mc > 1 ? 3 : 1);
    floodfill(mx / 2, my * 3 / 4, mc);
    outtextxy(8, my - 10, "RetroC BGI");
    settextstyle(DEFAULT_FONT, HORIZ_DIR, 2);
    settextjustify(CENTER_TEXT, CENTER_TEXT);
    outtextxy(mx / 2, my / 3, "Turbo");
    settextstyle(DEFAULT_FONT, VERT_DIR, 1);
    settextjustify(LEFT_TEXT, BOTTOM_TEXT);
    outtextxy(mx - 12, my - 4, "VERT");
    img = farmalloc(imagesize(0, 0, 40, 20));
    getimage(0, 0, 40, 20, img);
    putimage(mx - 50, my / 3, img, XOR_PUT);
    farfree(img);
    setviewport(mx / 3, my / 3, mx / 2, my / 2, 1);
    setcolor(mc);
    line(-100, -100, 1000, 1000);
    setviewport(0, 0, mx, my, 1);
}

int main(void)
{
    static int modes[][2] = { { CGA, CGAC0 }, { CGA, CGAC3 }, { CGA, CGAHI }, { EGA, EGALO }, { EGA, EGAHI },
                              { VGA, VGAMED }, { VGA, VGAHI }, { MCGA, MCGAHI } };
    int i, gd, gm, err;
    for (i = 0; i < 8; i++) {
        gd = modes[i][0]; gm = modes[i][1];
        initgraph(&gd, &gm, "");
        if ((err = graphresult()) != grOk) { printf("mode %d: %s\n", i, grapherrormsg(err)); continue; }
        scene();
        {
            unsigned long h = checksum();
            closegraph();
            printf("%-22s %08lX\n", getmodename(gm), h);
        }
    }
    gd = installuserdriver("SVGA256", NULL); gm = 0;
    initgraph(&gd, &gm, "");
    scene();
    {
        unsigned long h = checksum();
        closegraph();
        printf("%-22s %08lX\n", "320 x 200 x 256", h);
    }
    return 0;
}
