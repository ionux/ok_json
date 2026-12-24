/**********************************************************************************
 * This file is part of the OK_JSON project. You can always find the latest
 * version of this file and project at: https://github.com/ionux/ok_json/
 *
 * Copyright (c) 2026 Rich Morgan
 *
 * The MIT License (MIT)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy of
 * this software and associated documentation files (the "Software"), to deal in
 * the Software without restriction, including without limitation the rights to
 * use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of
 * the Software, and to permit persons to whom the Software is furnished to do so,
 * subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS
 * FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
 * COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
 * IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
 * CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 **********************************************************************************/

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* Include the implementation directly just like your unit tests */
#include "../src/ok_json.c"

/* Abort (which libFuzzer reports as a crash) when a getter breaks its contract
 * in a way the sanitizers cannot see, such as returning the wrong value. */
#define FUZZ_CHECK(cond) do { if (!(cond)) { abort(); } } while (0)

/**
 * @brief Check that a slice returned by a getter lies inside the input buffer
 * and really is the value of an object member, i.e. that the nearest
 * non-whitespace byte before it is a ':'.  An array element or a key wrongly
 * returned as a value fails this check.
 */
static void check_member_value(const OkJsonParser *parser, const char *start,
                               uint16_t length, OkJsonType type)
{
    const char *begin = parser->json;
    const char *end   = parser->json + parser->json_len;
    const char *p     = start;

    FUZZ_CHECK((start >= begin) && (start <= end));
    FUZZ_CHECK((size_t)length <= (size_t)(end - start));

    if (type == OKJ_STRING)
    {
        /* String slices exclude the quotes; step back over the opening one. */
        FUZZ_CHECK(p > begin);
        p--;
        FUZZ_CHECK(*p == '"');
    }

    do
    {
        FUZZ_CHECK(p > begin);
        p--;
    } while (okj_is_whitespace(*p) != 0U);

    FUZZ_CHECK(*p == ':');
}

/**
 * @brief Check that the span reported for a container is exactly right.  A
 * container taken from a valid document is itself a valid document, so parsing
 * the span on its own must succeed; a span that is too short or too long is a
 * syntax error.
 */
static void check_container_span(char *start, uint16_t length)
{
    OkJsonParser sub;

    okj_init(&sub, start, length);
    FUZZ_CHECK(okj_parse(&sub) == OKJ_SUCCESS);
}

/**
 * @brief Call every key-based getter with one key and check the results.
 * @param parsed_ok Non-zero if okj_parse() succeeded; containers are only
 *                  guaranteed to be closed in that case.
 */
static void exercise_getters(OkJsonParser *parser, const char *key,
                             uint16_t key_len, int parsed_ok)
{
    OkJsonString  str;
    OkJsonNumber  num;
    OkJsonBoolean boolean;
    OkJsonArray   arr;
    OkJsonObject  obj;
    OkJsonToken   tok;
    OkJsonType    type = OKJ_UNDEFINED;

    if (okj_get_token(parser, key, key_len, &tok) == OKJ_SUCCESS)
    {
        type = tok.type;
        FUZZ_CHECK(tok.is_key == 0U);
        check_member_value(parser, tok.start, tok.length, tok.type);
    }

    /* Each typed getter must succeed exactly when the value has its type. */
    if (okj_get_string(parser, key, key_len, &str) == OKJ_SUCCESS)
    {
        char     buf[16];
        uint16_t copied;

        FUZZ_CHECK(type == OKJ_STRING);
        check_member_value(parser, str.start, str.length, OKJ_STRING);

        copied = okj_copy_string(&str, buf, (uint16_t)sizeof(buf));
        FUZZ_CHECK((copied < sizeof(buf)) && (buf[copied] == '\0'));
        FUZZ_CHECK(memcmp(buf, str.start, copied) == 0);
    }
    else
    {
        FUZZ_CHECK(type != OKJ_STRING);
    }

    if (okj_get_number(parser, key, key_len, &num) == OKJ_SUCCESS)
    {
        FUZZ_CHECK(type == OKJ_NUMBER);
        check_member_value(parser, num.start, num.length, OKJ_NUMBER);
    }
    else
    {
        FUZZ_CHECK(type != OKJ_NUMBER);
    }

    if (okj_get_boolean(parser, key, key_len, &boolean) == OKJ_SUCCESS)
    {
        FUZZ_CHECK(type == OKJ_BOOLEAN);
        check_member_value(parser, boolean.start, boolean.length, OKJ_BOOLEAN);
    }
    else
    {
        FUZZ_CHECK(type != OKJ_BOOLEAN);
    }

    if (okj_get_array_raw(parser, key, key_len, &arr) == OKJ_SUCCESS)
    {
        uint16_t raw_count = arr.count;

        FUZZ_CHECK(type == OKJ_ARRAY);
        FUZZ_CHECK(arr.length > 0U);
        check_member_value(parser, arr.start, arr.length, OKJ_ARRAY);

        if (parsed_ok != 0)
        {
            check_container_span(arr.start, arr.length);
        }

        /* The non-raw getter differs only in enforcing the size limit. */
        FUZZ_CHECK((okj_get_array(parser, key, key_len, &arr) == OKJ_SUCCESS) ==
                   (raw_count <= OKJ_MAX_ARRAY_SIZE));
    }
    else
    {
        FUZZ_CHECK(type != OKJ_ARRAY);
        FUZZ_CHECK(okj_get_array(parser, key, key_len, &arr) != OKJ_SUCCESS);
    }

    if (okj_get_object_raw(parser, key, key_len, &obj) == OKJ_SUCCESS)
    {
        uint16_t raw_count = obj.count;

        FUZZ_CHECK(type == OKJ_OBJECT);
        FUZZ_CHECK(obj.length > 0U);
        check_member_value(parser, obj.start, obj.length, OKJ_OBJECT);

        if (parsed_ok != 0)
        {
            check_container_span(obj.start, obj.length);
        }

        FUZZ_CHECK((okj_get_object(parser, key, key_len, &obj) == OKJ_SUCCESS) ==
                   (raw_count <= OKJ_MAX_OBJECT_SIZE));
    }
    else
    {
        FUZZ_CHECK(type != OKJ_OBJECT);
        FUZZ_CHECK(okj_get_object(parser, key, key_len, &obj) != OKJ_SUCCESS);
    }
}

/**
 * @brief libFuzzer requires a single entry-point function called LLVMFuzzerTestOneInput.
 * It feeds random byte arrays of various sizes into your parser and then into every
 * getter to see if anything crashes, does an out-of-bounds read, or returns the
 * wrong value.
 *
 * IMPORTANT: This target uses a heap-allocated buffer of exactly `size` bytes
 * (NOT a fixed-size stack buffer).  A fixed-size buffer leaves slack bytes
 * past the logical end of input, so any out-of-bounds reads inside the parser
 * land in valid memory and AddressSanitizer never fires.  Tight heap
 * allocations put ASan's red zone immediately after the last valid byte so
 * that overreads are caught.
 */
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    /* ok_json has a hard limit; ignore inputs larger than it can handle */
    if (size > OKJ_MAX_JSON_LEN)
    {
        return 0;
    }

    /* Zero-length input is not a meaningful test — the parser API requires
     * json_len >= 1 to dereference any byte. */
    if (size == 0U)
    {
        return 0;
    }

    /* Heap-allocate a buffer of EXACTLY `size` bytes so the ASan red zone
     * sits immediately after the last byte of input.  Any read past
     * input_buf[size - 1] will be caught by the sanitizer. */
    char *input_buf = (char *)malloc(size);

    if (input_buf == NULL)
    {
        return 0;
    }

    memcpy(input_buf, data, size);

    OkJsonParser parser;

    okj_init(&parser, input_buf, (uint16_t)size);

    /* Syntax errors are expected with fuzzing, so a failed parse is fine.  The
     * getters run either way: they must stay memory-safe on whatever tokens
     * were produced before the error. */
    int parsed_ok = (okj_parse(&parser) == OKJ_SUCCESS) ? 1 : 0;

    FUZZ_CHECK(okj_count_elements(&parser) <= OKJ_MAX_TOKENS);
    FUZZ_CHECK((okj_count_objects(&parser) + okj_count_arrays(&parser)) <=
               okj_count_elements(&parser));

    /* Look up every string in the document, both keys and values, so that the
     * lookups actually hit and string values get the chance to be mistaken
     * for keys. */
    for (uint16_t i = 0U; i < parser.token_count; i++)
    {
        const OkJsonToken *t = &parser.tokens[i];

        if (t->type == OKJ_STRING)
        {
            /* Exact-size copy, so ASan also catches overreads of the key.  The
             * empty key gets one byte because malloc(0) may return NULL. */
            char *key = (char *)malloc((t->length > 0U) ? t->length : 1U);

            if (key != NULL)
            {
                memcpy(key, t->start, t->length);
                exercise_getters(&parser, key, t->length, parsed_ok);
                free(key);
            }
        }
    }

    free(input_buf);

    return 0;
}
