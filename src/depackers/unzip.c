/* Extended Module Player
 * Copyright (C) 1996-2021 Claudio Matsuoka and Hipolito Carraro Jr
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include "../common.h"
#include "depacker.h"
#include "miniz_zip.h"

static int test_zip(unsigned char *b)
{
	return b[0] == 'P' && b[1] == 'K' &&
		((b[2] == 3 && b[3] == 4) || (b[2] == '0' && b[3] == '0' &&
		b[4] == 'P' && b[5] == 'K' && b[6] == 3 && b[7] == 4));
}

#ifndef MINIZ_NO_ARCHIVE_APIS
/* MS-DOS date/time (no timezone) -> seconds since 1970 as if UTC, 0 if invalid */
static long dos_datetime_to_unix(mz_uint16 t, mz_uint16 d)
{
	static const int mdays[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
	int year = 1980 + (d >> 9), mon = (d >> 5) & 15, day = d & 31;
	int hour = t >> 11, min = (t >> 5) & 63, sec = (t & 31) * 2;
	long days;
	if (d == 0 || mon < 1 || mon > 12 || day < 1 || hour > 23 || min > 59 || sec > 59)
		return 0;
	days = (long)(year - 1970) * 365 + (year - 1969) / 4 + mdays[mon - 1] + day - 1;
	if (mon > 2 && (year % 4) == 0)
		days++;		/* 1980..2107: every 4th year is a leap year except 2100 */
	if (year > 2100 || (year == 2100 && mon > 2))
		days--;
	return ((days * 24 + hour) * 60 + min) * 60 + sec;
}

static size_t mz_zip_file_read_func(void *pOpaque, mz_uint64 ofs, void *pBuf, size_t n)
{
	if (hio_seek((HIO_HANDLE *)pOpaque, (long)ofs, SEEK_SET))
		return 0;

	return hio_read(pBuf, 1, n, (HIO_HANDLE *)pOpaque);
}
#endif

static int decrunch_zip(HIO_HANDLE *in, void **out, long *outlen)
{
#ifndef MINIZ_NO_ARCHIVE_APIS
	mz_zip_archive archive;
	char filename[MZ_ZIP_MAX_ARCHIVE_FILENAME_SIZE];
	mz_uint32 i;
	void *pBuf;
	size_t pSize;

	memset(&archive, 0, sizeof(archive));
	archive.m_pRead = mz_zip_file_read_func;
	archive.m_pIO_opaque = in;

	if (!mz_zip_reader_init(&archive, hio_size(in), 0)) {
		D_(D_CRIT "Failed to open archive: %s", mz_zip_get_error_string(archive.m_last_error));
		return -1;
	}
	
	i = in->archive_file_offset;
	for (; i < archive.m_total_files; i++) {
		if (mz_zip_reader_get_filename(&archive, i, filename, MZ_ZIP_MAX_ARCHIVE_FILENAME_SIZE) == 0) {
			D_(D_WARN "Could not get file name: %s", mz_zip_get_error_string(archive.m_last_error));
			continue;
		}
		if (mz_zip_reader_is_file_a_directory(&archive, i)) {
			D_(D_INFO "Skipping directory %s", filename);
			continue;
		}
		if (!mz_zip_reader_is_file_supported(&archive, i)) {
			D_(D_INFO "Skipping unsupported file %s", filename);
			continue;
		}
		if (libxmp_exclude_match(filename)) {
			D_(D_INFO "Skipping file %s", filename);
			continue;
		}

		pBuf = mz_zip_reader_extract_to_heap(&archive, i, &pSize, 0);
		if (!pBuf) {
			D_(D_CRIT "Failed to extract %s: %s", filename, mz_zip_get_error_string(archive.m_last_error));
			break;
		}

		{
			mz_uint16 dt, dd;
			in->archive_file_mtime = mz_zip_reader_get_dos_datetime(&archive, i, &dt, &dd) ?
				dos_datetime_to_unix(dt, dd) : 0;
		}
		mz_zip_reader_end(&archive);
		*out = pBuf;
		*outlen = pSize;

		if (in->filename) free(in->filename);
		in->filename = (char*)calloc(1, strlen(filename) + 1);
		strcpy(in->filename, filename);

		if (i < archive.m_total_files - 1) {
			in->archive_file_offset = i + 1;
			in->archive_file_done = 0;
		}
		else {
			in->archive_file_done = 1;
		}

		return 0;
	}

	mz_zip_reader_end(&archive);
#endif
	in->archive_file_done = 1;
	return -1;
}

const struct depacker libxmp_depacker_zip = {
	test_zip,
	decrunch_zip
};
