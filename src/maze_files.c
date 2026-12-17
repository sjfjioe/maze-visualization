/* 迷宫文件：文本存档的读写校验，以及 BMP 图片编码。 */
#include "maze.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

/* 把验证通过的迷宫和起终点写入文本流。
 * file 是可写的文本流，maze 是要保存的迷宫。成功返回 1。
 */
int maze_write(FILE *file, const Maze *maze)
{
    if (!maze_is_perfect(maze)) return 0;
    if (fprintf(file, "MAZE 1\n%d %d %d %d %d %lu %d\n", maze->cols, maze->rows,
                maze->start, maze->goal, maze->generator, (unsigned long)maze->seed,
                maze->weighted) < 0) return 0;
    for (int cell = 0; cell < maze->cols * maze->rows; ++cell) {
        if (fprintf(file, "%x%d%c", (unsigned)maze->passages[cell], maze->terrain[cell],
                    (cell + 1) % maze->cols == 0 ? '\n' : ' ') < 0) return 0;
    }
    return !ferror(file);
}

/* 读取一个十进制无符号整数，拒绝格式错误或超限的数值。
 * file 是读入流，value 接收数字，max 是允许的最大值。
 */
static int read_unsigned(FILE *file, uint32_t *value, uint32_t max)
{
    char token[24], *end;
    if (fscanf(file, "%23s", token) != 1 || token[0] < '0' || token[0] > '9' ||
        strlen(token) >= sizeof token - 1) return 0;
    errno = 0;
    unsigned long number = strtoul(token, &end, 10);
    if (errno == ERANGE || *end != '\0' || number > max) return 0;
    *value = (uint32_t)number;
    return 1;
}

/* 在临时迷宫中解析并校验存档，成功后替换输出对象。
 * file 是可读的文本流，maze 只在完整读取且校验通过后更新。
 */
int maze_read(FILE *file, Maze *maze)
{
    Maze loaded = {0};
    char token[24];
    uint32_t version, cols, rows, start, goal, algorithm, weighted;
    if (fscanf(file, "%23s", token) != 1 || strcmp(token, "MAZE") != 0 ||
        !read_unsigned(file, &version, 1) || version != 1 ||
        !read_unsigned(file, &cols, MAZE_MAX_SIDE) || !read_unsigned(file, &rows, MAZE_MAX_SIDE) ||
        !maze_valid_size((int)cols, (int)rows) || !read_unsigned(file, &start, cols * rows - 1) ||
        !read_unsigned(file, &goal, cols * rows - 1) || !read_unsigned(file, &algorithm, GEN_COUNT - 1) ||
        !read_unsigned(file, &loaded.seed, UINT32_MAX) || !read_unsigned(file, &weighted, 1)) return 0;

    /* 先读文件头，再逐格读通道位掩码和地形代价。 */
    loaded.cols = (int)cols;
    loaded.rows = (int)rows;
    loaded.start = (int)start;
    loaded.goal = (int)goal;
    loaded.generator = (Generator)algorithm;
    loaded.weighted = (int)weighted;
    for (int cell = 0; cell < loaded.cols * loaded.rows; ++cell) {
        if (fscanf(file, "%23s", token) != 1 || strlen(token) != 2) return 0;
        char wall = token[0];
        if (wall >= '0' && wall <= '9') loaded.passages[cell] = (unsigned char)(wall - '0');
        else if (wall >= 'a' && wall <= 'f') loaded.passages[cell] = (unsigned char)(wall - 'a' + 10);
        else return 0;
        if (token[1] != '1' && token[1] != '3' && token[1] != '5') return 0;
        loaded.terrain[cell] = (unsigned char)(token[1] - '0');
    }
    if (fscanf(file, "%23s", token) != EOF || ferror(file) || !maze_is_perfect(&loaded)) return 0;
    *maze = loaded; /* 完整读入并验证后，才替换当前迷宫。 */
    return 1;
}

/* 将整数的低位字节优先写入目标缓冲区。
 * dst 指向输出缓冲区，value 是原值，bytes 是要写的字节数。
 */
static void put_le(unsigned char *dst, uint32_t value, int bytes)
{
    for (int i = 0; i < bytes; ++i) dst[i] = (unsigned char)(value >> (8 * i));
}

/* 把墙、地形和起终点编码为 24 位 BMP 图片。
 * file 是可写的二进制流，maze 提供墙、地形和端点。成功返回 1。
 */
int maze_write_bmp(FILE *file, const Maze *maze)
{
    enum { SCALE = 8 };
    if (!maze_is_perfect(maze)) return 0;
    int width = maze->cols * SCALE + 1, height = maze->rows * SCALE + 1;
    int stride = (width * 3 + 3) & ~3;
    /* 先写 54 字节文件头。每行按 4 字节对齐。 */
    unsigned char header[54] = {'B', 'M'}, row[(MAZE_MAX_SIDE * SCALE + 1) * 3 + 3] = {0};
    put_le(header + 2, (uint32_t)(54 + stride * height), 4);
    put_le(header + 10, 54, 4);
    put_le(header + 14, 40, 4);
    put_le(header + 18, (uint32_t)width, 4);
    put_le(header + 22, (uint32_t)height, 4);
    put_le(header + 26, 1, 2);
    put_le(header + 28, 24, 2);
    put_le(header + 34, (uint32_t)(stride * height), 4);
    if (fwrite(header, 1, sizeof header, file) != sizeof header) return 0;

    /* BMP 的行由下往上，每像素按 B、G、R 写入，每行补齐到 4 字节。 */
    for (int y = height - 1; y >= 0; --y) {
        for (int x = 0; x < width; ++x) {
            uint32_t color = 0x243547;
            if (x < width - 1 && y < height - 1) {
                int cell = y / SCALE * maze->cols + x / SCALE;
                int grid_x = x % SCALE == 0, grid_y = y % SCALE == 0;
                if ((!grid_x || maze_neighbor(maze, cell, WEST) >= 0) &&
                    (!grid_y || maze_neighbor(maze, cell, NORTH) >= 0) && !(grid_x && grid_y)) {
                    color = 0xfffbef;
                    if (maze->terrain[cell] == 3) color = 0xd7e8b0;
                    if (maze->terrain[cell] == 5) color = 0xe3cbd5;
                    if (cell == maze->start) color = 0x48bf94;
                    if (cell == maze->goal) color = 0xf18073;
                    if (cell == maze->start && cell == maze->goal && x % SCALE < SCALE / 2)
                        color = 0x48bf94;
                }
            }
            put_le(row + 3 * x, color, 3);
        }
        if (fwrite(row, 1, (size_t)stride, file) != (size_t)stride) return 0;
    }
    return !ferror(file);
}
