/*
 * shell_prototype.c
 *
 * Minimal command engine prototype for Task #01 (Serial Shell/Command Engine).
 *
 * This is a Phase-1, hardware-free version: it reads lines from stdin
 * (standing in for the UART serial input) and dispatches them to command
 * handler functions using a generic, table-driven command engine.
 *
 * Once this logic is validated, the same `command_table` + `dispatch_command`
 * pattern gets reused inside a FreeRTOS task that reads bytes via uart_read()
 * instead of fgets() from stdin.
 *
 * Build:
 *   gcc shell_prototype.c -o shell
 *
 * Run:
 *   ./shell
 *
 * Try typing:
 *   ping
 *   echo hello world
 *   help
 *   exit
 */
 
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
 
#define MAX_LINE_LEN     128
#define MAX_ARGS         8
#define MAX_CMD_NAME_LEN 16
 
/* ------------------------------------------------------------------------
 * Command handler function signature.
 *
 * Every command function must match this signature so we can store them
 * as function pointers in a single generic table. This mirrors how the
 * real OBDH2 telecommand handlers (process_tc_ping_request, etc.) all
 * share the same (pkt, pkt_len, is_scheduled) signature so they can be
 * called generically from execute_tc()'s switch statement.
 *
 * argc: number of arguments (not counting the command name itself)
 * argv: array of argument strings
 *
 * Returns 0 on success, non-zero on error -- same convention as the
 * existing OBDH2 codebase (e.g. execute_tc returns an int status/error code).
 * ------------------------------------------------------------------------ */
typedef int (*command_func_t)(int argc, char *argv[]);
 
/* ------------------------------------------------------------------------
 * One entry in the command table: a name the user types, mapped to the
 * function that should run, plus a short help string.
 * ------------------------------------------------------------------------ */
typedef struct
{
    const char *name;
    command_func_t func;
    const char *help;
} command_entry_t;
 
/* Forward declarations of command handlers (defined below). */
static int cmd_ping(int argc, char *argv[]);
static int cmd_echo(int argc, char *argv[]);
static int cmd_help(int argc, char *argv[]);
static int cmd_exit(int argc, char *argv[]);
 
/* ------------------------------------------------------------------------
 * THE COMMAND TABLE.
 *
 * This is the generic, modular piece the task description asks for:
 * adding a new command later means adding ONE line here, not touching
 * the parser or dispatcher at all.
 * ------------------------------------------------------------------------ */
static const command_entry_t command_table[] = {
    { "ping", cmd_ping, "Check if the shell is alive (replies 'pong')" },
    { "echo", cmd_echo, "Print back the given arguments" },
    { "help", cmd_help, "List available commands" },
    { "exit", cmd_exit, "Exit the shell" },
};
 
static const int command_table_len = sizeof(command_table) / sizeof(command_table[0]);
 
/* Set to 1 by cmd_exit() to break the main loop. */
static int should_exit = 0;
 
/* ------------------------------------------------------------------------
 * Command implementations.
 * ------------------------------------------------------------------------ */
 
static int cmd_ping(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
 
    printf("pong\n");
 
    return 0;
}
 
static int cmd_echo(int argc, char *argv[])
{
    for (int i = 0; i < argc; i++)
    {
        printf("%s ", argv[i]);
    }
    printf("\n");
 
    return 0;
}
 
static int cmd_help(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
 
    printf("Available commands:\n");
 
    for (int i = 0; i < command_table_len; i++)
    {
        printf("  %-10s %s\n", command_table[i].name, command_table[i].help);
    }
 
    return 0;
}
 
static int cmd_exit(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
 
    should_exit = 1;
 
    return 0;
}
 
/* ------------------------------------------------------------------------
 * Parses a raw input line into argc/argv, splitting on whitespace.
 *
 * This is a simplified stand-in for what, on the real OBDH, would be
 * parsing a binary packet's fields. Here we are parsing human-typed text.
 *
 * NOTE: this modifies `line` in place (inserts '\0' at each space), and
 * argv[] ends up pointing INTO `line`'s memory. So `line` must stay alive
 * as long as argv is used.
 * ------------------------------------------------------------------------ */
static int parse_line(char *line, char *argv[], int max_args)
{
    int argc = 0;
    char *token = strtok(line, " \t\r\n");
 
    while ((token != NULL) && (argc < max_args))
    {
        argv[argc] = token;
        argc++;
        token = strtok(NULL, " \t\r\n");
    }
 
    return argc;
}
 
/* ------------------------------------------------------------------------
 * Looks up a command name in the table and calls its handler.
 *
 * This is the direct equivalent of execute_tc()'s switch statement in
 * process_tc.c, just implemented as a table lookup (by string) instead
 * of a switch (by byte value). Same idea: "find the right function and
 * call it."
 * ------------------------------------------------------------------------ */
static int dispatch_command(int argc, char *argv[])
{
    if (argc == 0)
    {
        /* Empty line, nothing to do. */
        return 0;
    }
 
    const char *cmd_name = argv[0];
 
    for (int i = 0; i < command_table_len; i++)
    {
        if (strcmp(cmd_name, command_table[i].name) == 0)
        {
            /* Found it -- call the matching handler.
             * argc-1/argv+1 strips the command name itself, so handlers
             * only see their own arguments. */
            return command_table[i].func(argc - 1, &argv[1]);
        }
    }
 
    printf("Unknown command: '%s' (try 'help')\n", cmd_name);
 
    return -1;
}
 
/* ------------------------------------------------------------------------
 * Main loop: stands in for the FreeRTOS serial task.
 *
 * Today: reads a line from stdin (keyboard), echoes nothing extra since
 * the terminal already echoes what you type.
 *
 * Later (Phase 2): this loop becomes a FreeRTOS task body. Instead of
 * fgets(stdin), it will call uart_read()/uart_read_available() to pull
 * bytes from the real serial port, buffer them until a newline, and then
 * call the SAME parse_line()/dispatch_command() functions unchanged.
 * That is the whole point of designing the engine this way: the parsing
 * and dispatch logic does not care where the bytes came from.
 * ------------------------------------------------------------------------ */
int main(void)
{
    char line[MAX_LINE_LEN];
    char *argv[MAX_ARGS];
 
    printf("OBDH2 shell prototype (Phase 1). Type 'help' for commands.\n");
 
    while (!should_exit)
    {
        printf("> ");
        fflush(stdout);
 
        if (fgets(line, sizeof(line), stdin) == NULL)
        {
            /* EOF (e.g. Ctrl+D) -- exit cleanly. */
            break;
        }
 
        int argc = parse_line(line, argv, MAX_ARGS);
 
        (void)dispatch_command(argc, argv);
    }
 
    printf("Shell exited.\n");
 
    return 0;
}
 