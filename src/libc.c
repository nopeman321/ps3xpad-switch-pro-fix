#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

void *memset(void *m, int c, size_t n)
{
	unsigned char *s = (unsigned char *)m;
	unsigned char uc = (unsigned char)c;

	if (n >= 8) {
		uint64_t pat = (uint64_t)uc * 0x0101010101010101ULL;
		while (((uintptr_t)s & 7U) != 0 && n > 0) {
			*s++ = uc;
			n--;
		}
		while (n >= 8) {
			*(uint64_t *)s = pat;
			s += 8;
			n -= 8;
		}
	}
	while (n-- != 0) {
		*s++ = uc;
	}

	return m;
}

void *memcpy(void *dst0, const void *src0, size_t len0)
{
	unsigned char *dst = (unsigned char *)dst0;
	const unsigned char *src = (const unsigned char *)src0;

	if (len0 >= 8 && ((((uintptr_t)dst ^ (uintptr_t)src) & 7U) == 0)) {
		while (((uintptr_t)dst & 7U) != 0 && len0 > 0) {
			*dst++ = *src++;
			len0--;
		}
		while (len0 >= 8) {
			*(uint64_t *)dst = *(const uint64_t *)src;
			dst += 8;
			src += 8;
			len0 -= 8;
		}
	} else if (len0 >= 4 && ((((uintptr_t)dst ^ (uintptr_t)src) & 3U) == 0)) {
		while (((uintptr_t)dst & 3U) != 0 && len0 > 0) {
			*dst++ = *src++;
			len0--;
		}
		while (len0 >= 4) {
			*(uint32_t *)dst = *(const uint32_t *)src;
			dst += 4;
			src += 4;
			len0 -= 4;
		}
	}

	while (len0--) {
		*dst++ = *src++;
	}

	return dst0;
}

void *memmove(void *dst0, const void *src0, size_t len)
{
	unsigned char *dst = (unsigned char *)dst0;
	const unsigned char *src = (const unsigned char *)src0;

	if (dst == src || len == 0) {
		return dst0;
	}
	if (dst < src) {
		return memcpy(dst0, src0, len);
	}
	dst += len;
	src += len;
	while (len--) {
		*--dst = *--src;
	}
	return dst0;
}

int memcmp(const void* s1, const void* s2,size_t n)
{
    const unsigned char *p1 = s1, *p2 = s2;
    while(n--)
        if( *p1 != *p2 )
            return *p1 - *p2;
        else
            *p1++,*p2++;
    return 0;
}


size_t strlen(const char *s) {
    const char *p = s;
    while (*s) ++s;
    return s - p;
}


char *strchr(const char *s, int c)
{
    while (*s != (char)c)
        if (!*s++)
            return 0;
    return (char *)s;
}


char *strstr(const char *s1, const char *s2)
{
    if (*s2 == '\0') {
        return (char *)s1;
    }
    for (; *s1 != '\0'; s1++) {
        if (*s1 == *s2) {
            const char *p1 = s1 + 1;
            const char *p2 = s2 + 1;
            while (*p1 != '\0' && *p2 != '\0' && *p1 == *p2) {
                p1++;
                p2++;
            }
            if (*p2 == '\0') {
                return (char *)s1;
            }
            if (*p1 == '\0') {
                return NULL;
            }
        }
    }
    return NULL;
}


int strncasecmp (const char *s1, const char *s2, size_t n)
{
  int c1, c2;
  while (n > 0)
    {
      c1 = *((unsigned char *)(s1++));
      if (c1 >= 'A' && c1 <= 'Z')
        c1 = c1 + ('a' - 'A');
      c2 = *((unsigned char *)(s2++));
      if (c2 >= 'A' && c2 <= 'Z')
        c2 = c2 + ('a' - 'A');
      if (c1 != c2)
        {
          return (c1 - c2);
        }
      if (c1 == '\0')
        {
          return 0;
        }
      --n;
    }
  return 0;
}

int strcasecmp (const char *s1, const char *s2)
{
    int c1, c2;
    while (*s1 && *s2)
    {
        c1 = *((unsigned char *)s1);
        c2 = *((unsigned char *)s2);
        if (c1 >= 'A' && c1 <= 'Z') c1 = c1 + ('a' - 'A');
        if (c2 >= 'A' && c2 <= 'Z') c2 = c2 + ('a' - 'A');
        if (c1 != c2)
            return c1 - c2;
        s1++; s2++;
    }
    // One or both strings ended
    c1 = *s1 ? *((unsigned char *)s1) : 0;
    c2 = *s2 ? *((unsigned char *)s2) : 0;
    if (c1 >= 'A' && c1 <= 'Z') c1 = c1 + ('a' - 'A');
    if (c2 >= 'A' && c2 <= 'Z') c2 = c2 + ('a' - 'A');
    return c1 - c2;
}

int strncmp(const char* s1, const char* s2, size_t n)
{
    if (n == 0) return 0;
    while (n && *s1 && *s2 && (*s1 == *s2))
    {
        s1++; s2++; n--;
    }
    if (n == 0) return 0;
    return (unsigned char)*s1 - (unsigned char)*s2;
}

int strcmp(const char* s1, const char* s2)
{
    while(*s1 && (*s1==*s2))
        s1++,s2++;
    return *(const unsigned char*)s1-*(const unsigned char*)s2;
}


char *strcpy(char *dest, const char* src)
{
    char *ret = dest;
    while (*dest++ = *src++)
        ;
    return ret;
}


char *strncpy(char *dest, const char *src, size_t n)
{
    char *ret = dest;
    do {
        if (!n--)
            return ret;
    } while (*dest++ = *src++);
    while (n--)
        *dest++ = 0;
    return ret;
}

char *strcat(char *dest, const char *src)
{
    char *ret = dest;
    while (*dest)
        dest++;
    while (*dest++ = *src++)
        ;
    return ret;
}

char *strtok_r(char *str, const char *delim, char **saveptr)
{
    if (saveptr == NULL || delim == NULL) {
        return NULL;
    }
    // If str is NULL, continue from saved pointer
    if (str == NULL) {
        str = *saveptr;
        if (str == NULL) return NULL;
    }
    // Skip leading delimiters
    str += strspn(str, delim);
    if (*str == '\0') {
        *saveptr = NULL;
        return NULL;
    }
    // Find end of token
    char *end = str + strcspn(str, delim);
    if (*end != '\0') {
        *end = '\0';
        *saveptr = end + 1;
    } else {
        *saveptr = NULL;
    }
    return str;
}

/* Existing non-reentrant strtok kept for compatibility, but now forwards to strtok_r */
char *strtok(char *str, const char *delim)
{
    static char *p = NULL;
    return strtok_r(str, delim, &p);
}

size_t strcspn(const char *s1, const char *s2)
{
    size_t ret=0;
    while(*s1)
        if(strchr(s2,*s1))
            return ret;
        else
            s1++,ret++;
    return ret;
}

size_t strspn(const char *s1, const char *s2)
{
    size_t ret=0;
    while(*s1 && strchr(s2,*s1++))
        ret++;
    return ret;
}

