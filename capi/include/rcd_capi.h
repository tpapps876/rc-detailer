/*
 * rcd_capi: stable C ABI over the engine, for P/Invoke from the C# Revit add-in
 * (and any other host). Everything crosses the boundary as UTF-8 JSON
 * (schemas rcd.model/1 in, rcd.result/1 out), so the ABI stays tiny and stable.
 */
#ifndef RCD_CAPI_H
#define RCD_CAPI_H

#ifdef _WIN32
#  ifdef RCD_CAPI_BUILD
#    define RCD_API __declspec(dllexport)
#  else
#    define RCD_API __declspec(dllimport)
#  endif
#else
#  define RCD_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

enum rcd_status {
    RCD_OK = 0,
    RCD_BAD_ARGUMENT = 1,   /* null pointer */
    RCD_FORMAT_ERROR = 2,   /* malformed JSON or wrong schema */
    RCD_MODEL_ERROR = 3,    /* invalid model, e.g. unknown pour in recipe */
    RCD_INTERNAL_ERROR = 4
};

/* Engine version, e.g. "0.3.0". Static string; do not free. */
RCD_API const char* rcd_version(void);

/*
 * Runs detailing. On RCD_OK, *result_json is an rcd.result/1 document.
 * On error, *result_json is {"error": "..."}. Always free it with rcd_free.
 */
RCD_API int rcd_run(const char* model_json, char** result_json);

/*
 * As rcd_run, and if log_json is not null, *log_json is an rcd.log/1 document: the engine's
 * stages, counts and timings for this run, ending with an ERROR record when it failed (the
 * stage that failed, e.g. "detail column C1", is logged too). Set on success and on error;
 * free it with rcd_free. Hosts write it to their own log file.
 */
RCD_API int rcd_run_with_log(const char* model_json, char** result_json, char** log_json);

/*
 * Proposes a pour recipe for the model's elements (floors, column / wall lifts, kickers,
 * casting order; the model's own recipe is ignored). On RCD_OK, *recipe_json is an rcd.recipe/1
 * document {"schema", "pourRecipe": [...]}; on error {"error": "..."}. log_json as in
 * rcd_run_with_log (may be null). Free both with rcd_free.
 */
RCD_API int rcd_propose_pours(const char* model_json, char** recipe_json, char** log_json);

/* Returns the built-in example model as rcd.model/1 JSON. Free with rcd_free. */
RCD_API char* rcd_example_model(void);

RCD_API void rcd_free(char* p);

#ifdef __cplusplus
}
#endif

#endif /* RCD_CAPI_H */
