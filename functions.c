#include "functions.h"
#include "config.h"

#include "commands.h"


size_t count_commands(const char *command_str, char delimiter)
{
    return count_char(command_str, delimiter);
}


size_t count_char(const char *str, char c)
{
    if (!str) return 0;
    size_t counter = 0;

    for (size_t i = 0; str[i] != '\0'; ++i)
    {
        if(str[i] == c)
        {
            counter++;
        }
    }

    return counter;
}


bool is_input_data_valid(const char *str)
{
    // Check if data is 8 or 16 bit
    if (!str) return false;
    const size_t nibble = strlen(str);

    if(nibble != 2 && nibble != 4)
    {
        return false;
    }

    // Check if input data does not contains invalid chars
    for (size_t j = 0; j < nibble; ++j)
    {
        if(str[j] != '?')
        {
            printf("Invalid input\n");
            return false;
        }
    }

    return true;
}

bool is_output_data_valid(const char *str)
{
    // Check if data is 8 or 16 bit
    if (!str) return false;
    const size_t nibble = strlen(str);

    if(nibble != 2 && nibble != 4)
    {
        return false;
    }

    // Check if output data does not contains invalid chars
    for (size_t j = 0; j < nibble; ++j)
    {
        if (hex2int(str[j]) < 0)
        {
            printf("Invalid input\n");
            return false;
        }
    }

    return true;
}


bool convert_to_hex(const char *str, uint32_t *value)
{
    if (!str || !value || !*str) return false;
    uint32_t result = 0;
    for (; *str; ++str) {
        const int digit = hex2int(*str);
        if (digit < 0 || result > (UINT32_MAX - (uint32_t)digit) / 16u) return false;
        result = result * 16u + (uint32_t)digit;
    }
    *value = result;
    return true;
}


int hex2int(char ch)
{
    if (ch >= '0' && ch <= '9')
        return ch - '0';
    if (ch >= 'A' && ch <= 'F')
        return ch - 'A' + 10;
    if (ch >= 'a' && ch <= 'f')
        return ch - 'a' + 10;
    return -1;
}


bool nibble2byte(uint nibble_1, uint nibble_2, uint8_t *value)
{
    if (!value || nibble_1 > 15u || nibble_2 > 15u) return false;
    *value = (uint8_t)(nibble_1 | (nibble_2 << 4));
    return true;
}


bool array2dec(const uint *array, size_t length, bool reversed, uint32_t *value)
{
    if (!array || !value || length == 0 || length > 32u) return false;
    uint32_t result = 0;
    for (size_t i = 0; i < length; ++i) {
        if (array[i] > 1u) return false;
        const size_t index = reversed ? length - i - 1u : i;
        result |= (uint32_t)array[i] << index;
    }
    *value = result;
    return true;
}


bool is_command_valid(uint command)
{
    switch(command)
    {
        case 0xD5: return true; break;
        case 0xD6: return true; break;
        case 0x90: return true; break;
        case 0x08: return true; break;
        case 0x10: return true; break;
        case 0x18: return true; break;

        case 0x68: return true; break;
        case 0x69: return true; break;
        case 0x6B: return true; break;
        case 0x6C: return true; break;
        case 0x6F: return true; break;
        case 0x70: return true; break;
        case 0x71: return true; break;

        case 0x48: return true; break;
        case 0x49: return true; break;
        case 0x4B: return true; break;
        case 0x4C: return true; break;
        case 0x4F: return true; break;
        case 0x50: return true; break;
        case 0x51: return true; break;

        case 0xE4: return true; break;
        case 0xC4: return true; break;
        case 0xE0: return true; break;
        case 0xE1: return true; break;
        case 0xE8: return true; break;
        case 0xC0: return true; break;
        case 0xC1: return true; break;
        case 0xE2: return true; break;
        case 0xC2: return true; break;

        default: return false; break;
    }
}


bool get_string(char *buffer, size_t capacity)
{
    if (!buffer || capacity == 0) return false;
    size_t i = 0;
    int ch;
    bool complete = true;
    while ((ch = getchar()) != EOF && ch != NEW_LINE && ch != '\n') {
        if (i < capacity - 1u) buffer[i++] = (char)ch;
        else complete = false;
    }
    buffer[i] = '\0';
    return complete && ch != EOF;
}

bool is_command_sync(const char *token)
{
    return token && strcmp(token, "SYNC") == 0;
}