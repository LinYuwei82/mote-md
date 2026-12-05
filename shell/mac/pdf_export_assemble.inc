#include "pdf_export_assemble_context.inc"
#include "pdf_export_assemble_page.inc"
#include "pdf_export_assemble_output.inc"

static NSData *pdfAssemble(PdfJob *job)
{
    PdfAssembleContext assembly(job, pdfAssemblePatterns());
    pdfCollectAssemblyFonts(assembly);

    for (size_t index = 0;
         index < job->pagePDFs.size() && index < job->pages.size(); ++index) {
        if (!pdfAssemblePage(assembly, index))
            return nil;
    }
    if (assembly.pageRefs.empty())
        return nil;

    const int catalogNum = pdfWriteDocumentRoots(assembly);
    return pdfSerializeDocument(assembly, catalogNum);
}
