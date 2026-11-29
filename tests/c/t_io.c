#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    FILE *fp;
    char line[80], name[20];
    int i, n, age, total = 0;
    long pos;
    double d;

    fp = fopen("TEST.DAT", "w");
    if (!fp) { printf("open failed\n"); return 1; }
    for (i = 1; i <= 5; i++) fprintf(fp, "line %d value %d\n", i, i * i);
    fclose(fp);

    fp = fopen("TEST.DAT", "r");
    while (fgets(line, sizeof line, fp)) printf("> %s", line);
    rewind(fp);
    fscanf(fp, "line %d value %d", &i, &n);
    printf("scanned %d %d\n", i, n);
    fseek(fp, 0L, SEEK_END);
    pos = ftell(fp);
    printf("size=%ld\n", pos);
    fclose(fp);

    fp = fopen("TEST.BIN", "wb");
    for (i = 0; i < 300; i++) fputc(i & 0xFF, fp);
    fclose(fp);
    fp = fopen("TEST.BIN", "rb");
    fseek(fp, 250L, SEEK_SET);
    printf("byte250=%d ", fgetc(fp));
    fseek(fp, -10L, SEEK_END);
    printf("byte290=%d tell=%ld\n", fgetc(fp), ftell(fp));
    fclose(fp);
    remove("TEST.DAT");
    remove("TEST.BIN");
    printf("removed=%d\n", fopen("TEST.DAT", "r") == NULL);

    /* stdin */
    printf("Name and age? ");
    scanf("%s %d", name, &age);
    printf("Hello %s, next year you are %d\n", name, age + 1);
    while (scanf("%d", &n) == 1) total += n;
    printf("total=%d\n", total);
    scanf("%lf", &d);
    gets(line);
    gets(line);
    printf("line=[%s]\n", line);
    n = sscanf("12 abc 3.5 ff", "%d %s %lf %x", &i, name, &d, &age);
    printf("sscanf n=%d %d %s %.1f %d\n", n, i, name, d, age);
    return 0;
}
