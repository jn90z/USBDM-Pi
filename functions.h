#ifndef USBDM_PI_FUNCTIONS_H
#define USBDM_PI_FUNCTIONS_H

#include <stdio.h>
#include "pico/stdlib.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

// Count how many commands are in a given string
size_t count_commands(const char *command_str, char delimiter);

size_t count_char(const char *str, char c);

bool is_input_data_valid(const char *str);

bool is_output_data_valid(const char *str);

// Convert from string to hexadecimal
bool convert_to_hex(const char *str, uint32_t *value);

// Convert a char rapresenting a hex value to an int rapresenting a decimal value
int hex2int(char ch);

bool nibble2byte(uint nibble_1, uint nibble_2, uint8_t *value);

bool array2dec(const uint *array, size_t length, bool reversed, uint32_t *value);

// Return whether a command is valid or not
bool is_command_valid(uint command);

// Get string from stdio
bool get_string(char *buffer, size_t capacity);

// Check if command is SYNC
bool is_command_sync(const char *token);

#endif /* USBDM_PI_FUNCTIONS_H */
