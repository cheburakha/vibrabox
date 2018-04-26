// #define CHUNKSIZE 16384
//
// bool compressFile(FILE_STRUCT* src_file, FILE_STRUCT* dst_file, int compressionLevel) {
// 	// Variables
// 	bool success = false;
// 	unsigned char inbuf[CHUNKSIZE], outbuf[CHUNKSIZE];
// 	int64_t infile_totalsize;
// 	unsigned int have;
// 	int ret, flush;
// 	z_stream compression_stream;
//
// 	// Open source file
// 	if( (src_file->stream = sd_file_open(src_file->path, "rb")) == NULL ) {
// 		systemlog_error("compressFile: unable to open input file [%s] !", src_file->path);
// 		return success;	// false
// 	}
// 	// Calculate source file size
// 	infile_totalsize = sd_file_size_fseek(src_file->stream);
// 	systemlog("compressFile: input filesize is [%lld]", infile_totalsize);
// 	// Check if source file size is correct
// 	if( infile_totalsize <= 0 || infile_totalsize > INT_MAX ) {
// 		systemlog_error("compressFile: incorrect input file size for [%s] !", src_file->path);
// 		sd_file_close(src_file->stream);
// 		return success;	// false
// 	}
// 	// Open destination file
// 	if( (dst_file->stream = sd_file_open(dst_file->path, "wb")) == NULL ) {
// 		systemlog_error("compressFile: unable to open output file [%s] !", dst_file->path);
// 		sd_file_close(src_file->stream);
// 		return success;	// false
// 	}
// 	// Init the z_stream - allocate deflate state
// 	compression_stream.zalloc = Z_NULL;
// 	compression_stream.zfree = Z_NULL;
// 	compression_stream.opaque = Z_NULL;
// 	// Compression init
// 	ret = deflateInit(&compression_stream, compressionLevel);
// 	if(ret != Z_OK) {
// 		systemlog_error("compressFile: deflateInit() failed!");
// 		sd_file_close(src_file->stream);
// 		sd_file_close(dst_file->stream);
//
// 		if(ret == Z_MEM_ERROR) systemlog_warn("compressFile: memory error");
// 		if(ret == Z_STREAM_ERROR) systemlog_warn("compressFile: stream error");
// 		return success;	// false
// 	}
// 	// Compression cycle until the end of source file
// 	bool nested_broken = false;
// 	do {
// 		compression_stream.avail_in = fread(inbuf, 1, CHUNKSIZE, src_file->stream);
// 		if( ferror(src_file->stream) ) {
// 			systemlog_error("compressFile: Failed reading from input file!");
// 			break;
// 		}
// 		flush = feof(src_file->stream) ? Z_FINISH : Z_NO_FLUSH;
// 		compression_stream.next_in = inbuf;
//
// 		/* run deflate() on input until output buffer not full, finish
// 		compression if all of source has been read in */
// 		do {
// 			compression_stream.avail_out = CHUNKSIZE;
// 			compression_stream.next_out = outbuf;
// 			ret = deflate(&compression_stream, flush);		// no bad return value
// 			assert(ret != Z_STREAM_ERROR);  				// state not clobbered
// 			have = CHUNKSIZE - compression_stream.avail_out;
// 			if( fwrite(outbuf, 1, have, dst_file->stream) != have || ferror(dst_file->stream) ) {
// 				systemlog_error("compressFile: Failed writing to output file!");
// 				nested_broken = true;
// 				break;
// 			}
// 		} while (compression_stream.avail_out == 0);
// 		assert(compression_stream.avail_in == 0);     // all input will be used
//
// 	// Done when last data in file processed
// 	} while (flush != Z_FINISH && !nested_broken);
// 	assert(ret == Z_STREAM_END);        // stream will be complete
//
// 	// Compression stop
// 	if ( deflateEnd(&compression_stream) != Z_OK ) {
// 		systemlog_error("compressFile: deflateEnd() failed!");
// 	}
// 	// Close files
// 	sd_file_close(src_file->stream);
// 	sd_file_close(dst_file->stream);
// 	return success;
// }
//
// static void CompressTask(void* pvParam) {
// 	static FILE_STRUCT src_file, dst_file;	// ~ 2048 bytes
//
// 	// Check SD card presence exlicitly
// 	if( BOX.sd.mounted ) {
// 		while (true) {
// 			// Find if source file is present
// 			if( sd_find_file_by_extension(BOX.settings.measured_dir, ".json", src_file.path) ) {
// 				// Create destination file by it's source name + extension
// 				systemlog("CompressTask: got file available [%s]", src_file.path);
// 				snprintf(dst_file.path, sizeof(dst_file.path), "%s.zip", src_file.path );
// 				if( !sd_file_create(dst_file.path) ) {
// 					systemlog_error("CompressTask: unable to create file [%s] !", dst_file.path);
// 					vTaskDelay(2000 / portTICK_PERIOD_MS);
// 					continue;
// 				}
// 				systemlog("CompressTask: output file [%s] created", dst_file.path);
// 				// Do compression
// 				compressFile(&src_file, &dst_file, Z_DEFAULT_COMPRESSION);	// Z_BEST_COMPRESSION
// 				vTaskDelay(2000 / portTICK_PERIOD_MS);
// 			}
// 		}
// 	}
// 	BOX.xCompressTask = NULL;
// 	vTaskDelete(NULL);
// }
