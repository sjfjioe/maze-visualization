/* 对比实验：重复计时、测量迷宫形态、汇总样本并提供命令行入口。 */
#include "maze.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif

enum { TIMING_REPEATS = 5 };

/* 返回毫秒计时值，供耗时差值与动画时钟使用。 */
double maze_now_ms(void)
{
#ifdef _WIN32
    static LARGE_INTEGER frequency;
    LARGE_INTEGER counter;
    if (frequency.QuadPart == 0) QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&counter);
    return (double)counter.QuadPart * 1000.0 / (double)frequency.QuadPart;
#else
    return (double)clock() * 1000.0 / CLOCKS_PER_SEC;
#endif
}

/* 从指定算法开始轮换，每种算法无动画计时五次。
 * maze 是同一张待测地图，results 按算法编号保存结果，offset 指定先跑哪种算法。
 */
static int compare_in_order(const Maze *maze, SearchMetrics results[SEARCH_COUNT], int offset)
{
    SearchResult search;
    for (int i = 0; i < SEARCH_COUNT; ++i) {
        SearchAlgorithm algorithm = (SearchAlgorithm)((i + offset) % SEARCH_COUNT);
        double start = maze_now_ms();
        for (int repeat = 0; repeat < TIMING_REPEATS; ++repeat) {
            if (!maze_search(maze, algorithm, &search, NULL, NULL)) return 0;
        }
        double elapsed = maze_now_ms() - start;
        results[algorithm] = (SearchMetrics){search.path_cells - 1, search.visited, search.cost,
                                            elapsed / TIMING_REPEATS};
    }
    return 1;
}

/* 在当前迷宫和相同端点上取得各算法的指标。
 * maze 包含当前地图及端点，results 按算法编号接收指标。
 */
int maze_compare(const Maze *maze, SearchMetrics results[SEARCH_COUNT])
{
    return compare_in_order(maze, results, 0);
}

/* 统计分叉和死胡同，并沿二度格测量走廊。
 * maze 提供通道，trial 接收平均走廊长度、最长走廊和两项比例。
 */
static void measure_shape(const Maze *maze, BenchmarkTrial *trial)
{
    int cells = maze->cols * maze->rows, junctions = 0, dead_ends = 0;
    int corridor_count = 0, total_length = 0;
    unsigned char degree[MAZE_MAX_CELLS] = {0};
    for (int cell = 0; cell < cells; ++cell) {
        for (Direction d = NORTH; d < DIRECTION_COUNT; ++d) {
            if (maze_neighbor(maze, cell, d) >= 0) ++degree[cell];
        }
        junctions += degree[cell] >= 3;
        dead_ends += degree[cell] == 1;
    }

    /* 从每个端点沿每条通道走到下一个非 2 度格。每条走廊会被正反各数一次。 */
    for (int cell = 0; cell < cells; ++cell) {
        if (degree[cell] == 2) continue;
        for (Direction d = NORTH; d < DIRECTION_COUNT; ++d) {
            int current = maze_neighbor(maze, cell, d), previous = cell, length = 1;
            if (current < 0) continue;
            while (degree[current] == 2) {
                for (Direction step = NORTH; step < DIRECTION_COUNT; ++step) {
                    int next = maze_neighbor(maze, current, step);
                    if (next < 0 || next == previous) continue;
                    previous = current;
                    current = next;
                    ++length;
                    break;
                }
            }
            ++corridor_count;
            total_length += length;
            if (length > trial->longest) trial->longest = length;
        }
    }
    trial->corridor = (double)total_length / corridor_count;
    trial->junction_percent = 100.0 * junctions / cells;
    trial->dead_end_percent = 100.0 * dead_ends / cells;
}

/* 每种生成方法取二十个种子，保留原始记录并求均值。
 * cols 和 rows 是列数和行数，start 和 goal 是固定端点。seed 用于派生样本种子，weighted 控制地形，summary 接收样本与均值。
 */
int maze_benchmark(int cols, int rows, int start, int goal, uint32_t seed, int weighted,
                   Benchmark *summary)
{
    if (!maze_valid_size(cols, rows) || (unsigned)start >= (unsigned)(cols * rows) ||
        (unsigned)goal >= (unsigned)(cols * rows)) return 0;
    Maze maze;
    memset(summary, 0, sizeof *summary);
    summary->cols = cols;
    summary->rows = rows;
    summary->start = start;
    summary->goal = goal;
    summary->seed = seed;
    summary->weighted = weighted != 0;

    /* 按生成算法分组。同一张迷宫上的所有寻路方法共用端点。 */
    for (Generator generator = GEN_DFS; generator < GEN_COUNT; ++generator) {
        for (int i = 0; i < BENCHMARK_TRIALS; ++i) {
            BenchmarkTrial *trial = &summary->trials[generator][i];
            /* 同一个样本号在三种生成方法中使用同一输入种子。 */
            trial->seed = seed + (uint32_t)i * UINT32_C(2654435769);
            if (!maze_generate(&maze, cols, rows, generator, trial->seed, NULL, NULL)) return 0;
            maze.start = start;
            maze.goal = goal;
            maze_set_terrain(&maze, weighted);
            measure_shape(&maze, trial);
            if (!compare_in_order(&maze, trial->metrics, i)) return 0;

            /* 保留单次样本，同时累计这一组的指标，最后统一求均值。 */
            summary->corridor[generator] += trial->corridor;
            summary->longest[generator] += trial->longest;
            summary->junction_percent[generator] += trial->junction_percent;
            summary->dead_end_percent[generator] += trial->dead_end_percent;
            for (int a = 0; a < SEARCH_COUNT; ++a) {
                AverageMetrics *average = &summary->metrics[generator][a];
                SearchMetrics sample = trial->metrics[a];
                average->steps += sample.steps;
                average->visited += sample.visited;
                average->cost += sample.cost;
                average->milliseconds += sample.milliseconds;
            }
        }
        summary->corridor[generator] /= BENCHMARK_TRIALS;
        summary->longest[generator] /= BENCHMARK_TRIALS;
        summary->junction_percent[generator] /= BENCHMARK_TRIALS;
        summary->dead_end_percent[generator] /= BENCHMARK_TRIALS;
        for (int a = 0; a < SEARCH_COUNT; ++a) {
            AverageMetrics *average = &summary->metrics[generator][a];
            average->steps /= BENCHMARK_TRIALS;
            average->visited /= BENCHMARK_TRIALS;
            average->cost /= BENCHMARK_TRIALS;
            average->milliseconds /= BENCHMARK_TRIALS;
        }
    }
    return 1;
}

/* 把每个样本的形态和寻路指标逐行写入 CSV。
 * file 是可写的文本流，summary 保存本轮实验的原始样本。
 */
int maze_write_csv(FILE *file, const Benchmark *summary)
{
    if (fprintf(file, "generator,trial,base_seed,seed,cols,rows,start,goal,weighted,algorithm,"
                      "steps,visited,cost,milliseconds,mean_corridor,longest_corridor,junction_pct,dead_end_pct\n") < 0)
        return 0;
    for (int g = 0; g < GEN_COUNT; ++g) {
        for (int i = 0; i < BENCHMARK_TRIALS; ++i) {
            const BenchmarkTrial *trial = &summary->trials[g][i];
            for (int a = 0; a < SEARCH_COUNT; ++a) {
                SearchMetrics m = trial->metrics[a];
                if (fprintf(file, "%s,%d,%lu,%lu,%d,%d,%d,%d,%d,%s,%d,%d,%d,%.6f,%.6f,%d,%.6f,%.6f\n",
                            generator_names[g], i + 1, (unsigned long)summary->seed,
                            (unsigned long)trial->seed, summary->cols, summary->rows,
                            summary->start, summary->goal, summary->weighted, search_names[a],
                            m.steps, m.visited, m.cost, m.milliseconds, trial->corridor, trial->longest,
                            trial->junction_percent, trial->dead_end_percent) < 0) return 0;
            }
        }
    }
    return !ferror(file);
}

/* 在控制台打印算法指标和迷宫形态的均值表。
 * summary 提供待打印的实验条件和均值。
 */
static void print_benchmark(const Benchmark *summary)
{
    printf("%d x %d | %d mazes per generator | base seed %lu | weighted %d\n",
           summary->cols, summary->rows, BENCHMARK_TRIALS, (unsigned long)summary->seed, summary->weighted);
    printf("%-16s %-19s %9s %9s %9s %11s\n", "Generator", "Search", "Steps", "Visited", "Cost", "Time (ms)");
    for (int g = 0; g < GEN_COUNT; ++g) {
        for (int a = 0; a < SEARCH_COUNT; ++a) {
            AverageMetrics m = summary->metrics[g][a];
            printf("%-16s %-19s %9.2f %9.2f %9.2f %11.4f\n", generator_names[g], search_names[a],
                   m.steps, m.visited, m.cost, m.milliseconds);
        }
    }
    printf("\n%-16s %14s %14s %14s %14s\n", "Generator", "Mean corridor", "Mean longest", "Junction %", "Dead end %");
    for (int g = 0; g < GEN_COUNT; ++g) {
        printf("%-16s %14.2f %14.2f %14.2f %14.2f\n", generator_names[g], summary->corridor[g],
               summary->longest[g], summary->junction_percent[g], summary->dead_end_percent[g]);
    }
}

/* 校验命令行整数的格式和范围。
 * text 是原始参数，max 是数值上限，out 接收合法结果。
 */
static int parse_uint(const char *text, uint32_t max, uint32_t *out)
{
    char *end;
    if (*text < '0' || *text > '9') return 0;
    errno = 0;
    unsigned long n = strtoul(text, &end, 10);
    if (errno == ERANGE || *end || n > max) return 0;
    *out = (uint32_t)n;
    return 1;
}

/* 解析验收或实验命令，并返回进程退出码。
 * argc 和 argv 是程序收到的参数数量和文本。
 */
int maze_command_line(int argc, char *argv[])
{
    if (argc == 2 && strcmp(argv[1], "--verify") == 0) return verify_all();
    if (argc >= 2 && argc <= 7 && argc != 3 && strcmp(argv[1], "--bench") == 0) {
        uint32_t cols = 40, rows = 40, seed = 28028, weighted = 0;
        if ((argc < 4 || (parse_uint(argv[2], MAZE_MAX_SIDE, &cols) && parse_uint(argv[3], MAZE_MAX_SIDE, &rows))) &&
            (argc < 5 || parse_uint(argv[4], UINT32_MAX, &seed)) &&
            (argc < 6 || parse_uint(argv[5], 1, &weighted)) && maze_valid_size((int)cols, (int)rows)) {
            Benchmark summary;
            if (!maze_benchmark((int)cols, (int)rows, 0, (int)(cols * rows) - 1, seed, (int)weighted, &summary)) {
                fputs("Benchmark failed.\n", stderr);
                return 1;
            }
            print_benchmark(&summary);
            if (argc == 7) {
                FILE *file = fopen(argv[6], "w");
                if (!file) {
                    perror(argv[6]);
                    return 1;
                }
                int ok = maze_write_csv(file, &summary);
                if (fclose(file) != 0) ok = 0;
                if (!ok) {
                    fputs("CSV write failed.\n", stderr);
                    return 1;
                }
            }
            return 0;
        }
    }
    fputs("Maze.exe --verify\nMaze.exe --bench [cols rows [seed [weighted(0|1) [csv_path]]]]\n", stderr);
    return 2;
}
