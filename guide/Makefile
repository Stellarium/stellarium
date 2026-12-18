# Makefile for the Stellarium User Guide (SUG)
# Required tools:
# WINDOWS 
# ========
# It is possible to run make from the Windows command shell or from Linux-like environments: CygWin, Ubuntu shell or at least the Git shell. 
# If cygwin or Ubuntu are your favorite environments and you have already installed TeXlive there, 
# you won't need MiKTeX, but can use the existing installations. Else install these tools:
# * make and touch from GnuWin32
# * MiKTeX from http://miktex.org. Configure it to auto-download packages as required.
# * pdftk.exe from https://www.pdflabs.com/tools/pdftk-server/ or the pdftk.exe in the program folder of the "private" GUI version.
# * GhostScript from https://www.ghostscript.com. Make sure to have the distribution's bin directory in PATH.
# GIT shell: Install these tools and just make sure they are found in PATH!
# CygWin: To build SUG with native tools, install the relevant packages from the Cygwin repository; alternatively, the Windows tools will be called
# Ubuntu: apt-get install make texlive-full gs pdftk. On Windows' Ubuntu shell, the native Windows tools can be used if available in PATH.
#
# LINUX
# =======
# Debian, Ubuntu: apt-get install make texlive-full gs pdftk. 
# Others: make sure to install the abovementioned packages for your distribution.
#
# MACOS
# =====
# TeX Live: install it via MacTeX from: https://tug.org/mactex/mactex-download.html.
#   Double-click on the package to install it, then follow the instructions to install
#   Ghostscript, Ghostscript-Extras and TeX Live itself. If you only need TeX to build SUG,
#   GUI Applications are not needed.
# pdftk: install it via brew: `brew install pdftk-java`.



# We try to detect Windows or other system to configure the tool names properly. 
# Problem: Ubuntu shell on Windows does not know environment variable OS. 
# https://stackoverflow.com/questions/38086185/how-to-check-if-a-program-is-run-in-bash-on-ubuntu-on-windows-and-not-just-plain
#
# On Windows with git shell, Ubuntu bash or cygwin, use rm and mv, not del and move. 
# Note that make resets SHELL to sh.exe. 
# Cygwin/Ubuntu/MinGW/Git shell's version includes full path name with forward-slash, signalling bash use.
# So far we can also assume that we are on pure (poor) Windows commandline if SHELL=sh.exe

PDFLATEX=pdflatex
HTLATEX=htlatex
BIBER=biber
MAKEINDEX=makeindex
MAKE4HT=make4ht
COPY=cp "$(1)" "$(2)"
MKDIR=mkdir "$(1)"
RMDIR=rm -rf "$(1)"

ifeq ($(OS),Windows_NT) # variable OS not set under Win10/Ubuntu!
	ifeq ($(findstring /sh, $(SHELL)),/sh)
		RM=rm -fr
		MV=mv
		ifeq ($(findstring gs,$(shell which gs 2>/dev/null)),gs)
			GS=gs
		else
			ifeq ($(findstring gswin64c,$(shell which gswin64c 2>/dev/null)),gswin64c)
				GS=gswin64c.exe
			else
				GS=gswin32c.exe
			endif
			MAKE4HT=make4ht.exe
		endif
		PDFTK=pdftk
	else # cmd shell. TODO: hide error message of "where".
		RM=del /Q
		MV=rename
		COPY=copy /Y "$(subst /,\,$(1))" "$(subst /,\,$(2))"
		MKDIR=mkdir "$(subst /,\,$(1))"
		RMDIR=if exist "$(1)" rmdir /S /Q "$(1)"
		ifeq ($(findstring gswin64c,$(shell where gswin64c)),gswin64c)
				GS=gswin64c.exe
			else
				GS=gswin32c.exe
			endif
		PDFTK=pdftk.exe
		MAKE4HT=make4ht.exe
		EXTRACTBB := $(if $(shell where /q extractbb && echo yes),extractbb,ebb)
	endif
else 
	# OS not Windows on most Non-Windows environments, but may still be Ubuntu bash on Windows! 
	# In essence, if tool not found, fall back to that tools' names from the Windows environment.
	# It is assumed that at least the Windows tools are configured to lie in PATH.
	ifneq ($(findstring pdflatex, $(shell which pdflatex)),pdflatex)
		PDFLATEX=pdflatex.exe
	endif
	ifneq ($(findstring htlatex, $(shell which htlatex)),htlatex)
		HTLATEX=htlatex.exe
	endif
	ifneq ($(findstring biber, $(shell which biber)),biber)
		BIBER=biber.exe
	endif
	ifneq ($(findstring makeindex, $(shell which makeindex)),makeindex)
		MAKEINDEX=makeindex.exe
	endif
	ifneq ($(findstring pdftk, $(shell which pdftk)),pdftk)
		PDFTK=pdftk.exe
	else	
		PDFTK=pdftk
	endif
	ifneq ($(findstring gs,$(shell which gs)),gs)
		GS=gswin64c.exe
	else
		GS=gs
	endif
	RM=rm -fr 
	MV=mv
	SHELL=/bin/bash
endif

# htlatex needs .xbb files. Some TeX installations provide only the older ebb name.
ifndef EXTRACTBB
EXTRACTBB := $(shell command -v extractbb || command -v ebb || command -v extractbb.exe || command -v ebb.exe || echo extractbb)
endif

PICSpdf=$(wildcard Images/*.pdf)
PICSpdfpng=${PICSpdf:.pdf=.png}
PICSpng=$(wildcard Images/*.png) ${PICSpdfpng}
PICSjpg=$(wildcard Images/*.jpg)
PICSbbx=$(subst .png,.xbb, ${PICSpng}) $(subst .jpg,.xbb, ${PICSjpg})

GUIDEtex=$(sort $(wildcard *.tex *.cls *.bib *.def) version.tex)
# Ignore PNGs left in Images/ by pdf2png or TeX4ht.
GUIDEpng=$(filter-out ${PICSpdfpng} ${PICSpdf:.pdf=-.png},$(wildcard Images/*.png))
# Keep source PDFs for figures that refer to them explicitly.
GUIDEimages=${GUIDEpng} ${PICSjpg} ${PICSpdf} $(wildcard Images/*.svg Images/*.txt)

PDFdir=build-pdf
PDFcompile=${PDFLATEX} -output-directory="${PDFdir}"
PDFindex=${MAKEINDEX} -s indexstyle.ist -o "${PDFdir}/guide.ind" -t "${PDFdir}/guide.ilg" "${PDFdir}/guide.idx"

HTMLdir=build-html
HTMLtex=$(addprefix ${HTMLdir}/,$(wildcard *.tex) htFixes.cfg guide.mk4 umvs.htf)
HTMLstaged=$(addprefix ${HTMLdir}/,${GUIDEtex} htFixes.cfg guide.mk4 umvs.htf ${GUIDEimages})
HTMLassets=$(addprefix ${HTMLdir}/,${PICSpdfpng} $(addsuffix .xbb,$(basename ${GUIDEpng} ${PICSpdfpng} ${PICSjpg})))


.DEFAULT:
.PHONY: help diag clean distclean guide pdf manual SUG html

.SUFFIXES:
.SUFFIXES: .tex .aux .log .lot .lof .toc .bbl .ind .dvi .pdf .eps .jpg .png .html .ps

# This is to keep intermediate files until explicitly removed with make clean.
.SECONDARY:


help:
	@echo               Stellarium Manual Options
	@echo               ==========================
	@echo PDFLaTeX creates the prettiest PDF, but it is quite large.
	@echo targets: 
	@echo clean: remove intermediate files.
	@echo distclean: also remove the PDF targets SUG.pdf, guide.pdf
	@echo pdf = guide = manual = guide.pdf :  Stellarium User Guide \(hi-res\)
	@echo SUG = SUG.pdf : as final target applies compression via GhostScript \(slow!\)
	@echo html: create online version. \(EXPERIMENTAL, WIP\)
	@echo diag: print some diagnostics about tool names.

clean:
	${RM} *~ core *.aux *.log *.lof *.toc *.out *.blg *.bcf *.bbl *.idx *.ilg *.ind *.ptc
	${RM} *.run.xml *.4ct *.4tc *.tmp *.dvi guide_meta.txt *.html *.lg *.idv *.css *.svg *.xref guide*.png 
	$(call RMDIR,${PDFdir})
	$(call RMDIR,${HTMLdir})

distclean: clean
	${RM} guide.pdf SUG.pdf ${PICSbbx} html

manual: guide.pdf

guide: guide.pdf

pdf: guide.pdf 

dvi: guide.dvi

html: ${HTMLdir}/guide.html

# Installation notes for some tools:
# Use any recent LaTeX distribution like TeXlive (Linux) or MiKTeX 2.9 or later. 

# The size reduction will need GhostScript and some add-on tools.
# 2 options were explored on Windows 10's Ubuntu 14.04 LTS: 
# * install https://github.com/pts/pdfsizeopt 
#   sudo apt-get install default-jre 
#   download Multivalent.jar from https://sourceforge.net/projects/multivalent/?source=typ_redirect and put it into PATH
#   The official project seems defunct. Found old version at  http://www.accountingenhancements.com/multivalent.sourceforge.net/files/Multivalent20060102.jar 
#   run target SUG.pdf
# * optpdf. This removes the opening view settings from the PDF which have to be restored with pdfmark hacks.
#   We also need pdftk for this.
# --> make SUG.pdf

# ================ GENERAL RULES ==================================

${PDFdir} ${HTMLdir} ${HTMLdir}/Images:
	$(call MKDIR,$@)
${HTMLdir}/Images: | ${HTMLdir}

# TODO: A rule that securely detects when guide.pdf is complete and no more action is required. Probably we need to make out own logfile grep for "Rerun Latex" and a stop file target.
# Issue: bbl depends on bcf which is created on every run. Likewise, ind depends in idx. We should detect when pdflatex does not emit a warning about changed page numbers.
# Currently, we assume page numbers have settled by the 3rd run, and artificially change the file ages with touch to convince make to stop.

# Rerun MakeIndex after typesetting the contents and bibliography to pick up updated page numbers.
guide.pdf: ${PDFdir}/guide.ind ${PDFdir}/guide.bbl
	${PDFcompile} '\PassOptionsToPackage{draft}{graphicx}\input guide.tex'
	${PDFindex}
	${PDFcompile} '\PassOptionsToPackage{draft}{graphicx}\input guide.tex'
	${PDFcompile} guide.tex
	@touch -c "${PDFdir}/guide.ind" "${PDFdir}/guide.bbl"
	$(call COPY,${PDFdir}/guide.pdf,$@)
	@touch -c $@

guide.dvi : guide.tex
	+make ${PICSpng}
	+make ${PICSbbx}
	latex $<

# Depend directly on the log because parallel make can cache timestamps of the
# auxiliary files before the pdfLaTeX recipe updates them.
${PDFdir}/guide.ind: ${PDFdir}/guide.idx ${PDFdir}/guide.aux ${PDFdir}/guide.log
	${PDFindex}

${PDFdir}/guide.bbl: ${PDFdir}/guide.bcf guide.bib ${PDFdir}/guide.log
	${BIBER} --output-directory "${PDFdir}" guide

${PDFdir}/guide.idx ${PDFdir}/guide.toc ${PDFdir}/guide.bcf ${PDFdir}/guide.aux: ${PDFdir}/guide.log

${PDFdir}/guide.log: $(wildcard *.tex) LegrandOrangeBook.cls | ${PDFdir}
	${PDFcompile} '\PassOptionsToPackage{draft}{graphicx}\input guide.tex'

SUG SUG.pdf: ${PDFdir}/guide_opt.pdf
	$(call COPY,$<,SUG.pdf)
	cd "${PDFdir}" && ${RM} guide_opt.pdf

${PDFdir}/%_meta.txt: %.pdf | ${PDFdir}
	${PDFTK} "$<" dump_data_utf8 > "$@"

# Reduced file size by 65%. But we need to restore some meta info.
${PDFdir}/%_opt.pdf: %.pdf ${PDFdir}/%_meta.txt %_pdfmark.ps
	${GS} -sDEVICE=pdfwrite -dCompatibilityLevel=1.6 -dNOPAUSE -dQUIET -dBATCH -sOutputFile="${PDFdir}/$*_gswrite.pdf" "$*.pdf" "$*_pdfmark.ps"
	${PDFTK} "${PDFdir}/$*_gswrite.pdf" update_info_utf8 "${PDFdir}/$*_meta.txt" output "$@"
	cd "${PDFdir}" && ${RM} $*_gswrite.pdf $*_meta.txt

pdf2png: $(subst .pdf,.png, ${PICSpdf})

Images/%.png : Images/%.pdf
	XDG_CONFIG_HOME="$(CURDIR)/imagemagick-config" convert "$<" "$@"

%.xbb: %.png
	"${EXTRACTBB}" -x "$<"

%.xbb: %.jpg
	"${EXTRACTBB}" -x "$<"

## pdfsizeopt unfortunately hardly makes the SUG smaller :-(	
## But it is recommended to run Multivalent after that!
## NOPE! It destroys images.
#SUG.pdf : guide.pdf	
#	pdfsizeopt $< $@
#	java -classpath Multivalent20060102.jar tool.pdf.Compress -jpeg $@
#	mv SUG-o.pdf SUG.pdf

htdia:
	@echo Want to create ${PICSbbx}


# HTML: Work in progress. I run into many issues that have been discussed in various TeX fora.
# TODO: Whoever knows about htlatex/tex4ht is welcome to help in fixing formatting macros or properly
# configuring the build of a friendly frame set.
# it seems tex4ht needs more than just running htlatex, but we need some configuration file.
#guide.html: guide.bbl guide.ind
#
# See https://github.com/michal-h21/helpers4ht/wiki/tex4ht-tutorial
# htlatex filename "options for tex4ht.sty" "options for tex4ht" "options for t4ht" "LaTeX options"

# Ubuntu 22.04 ships make4ht v0.3j in texlive-extra-utils. Its --output-dir
# publishes the finished files but leaves intermediates in the working
# directory, and it has no --build-dir option. Run from build-html/ and copy
# the inputs there so LaTeX, Biber, and the image tools can use relative paths.
${HTMLstaged}: ${HTMLdir}/%: % | ${HTMLdir}/Images
	$(call COPY,$<,$@)

${HTMLdir}/Images/%.png: Images/%.pdf | ${HTMLdir}/Images
	XDG_CONFIG_HOME="$(CURDIR)/imagemagick-config" convert "$<" "$@"

html-draft: ${HTMLstaged} ${HTMLassets}
	@echo Shell is $(SHELL)
	cd "${HTMLdir}" && make4ht --output-dir ../html --utf8 guide -m draft guide "htFixes"


# GZ we don't use the htlatex command script because it does not call biber or makeindex. 
# guide.mk4 is a config file for Stellarium HTML Guide to be processed by make4ht. See https://github.com/michal-h21/make4ht for details.

${HTMLdir}/guide.html: ${HTMLtex} ${HTMLassets} | ${HTMLstaged}
	@echo Shell is $(SHELL)
	cd "${HTMLdir}" && ${MAKE4HT} --output-dir ../html --utf8 guide "htFixes"
#	make4ht --output-dir html --utf8 guide "htFixes" " -cunihtf -utf8"
#	${HTLATEX} guide "htFixes" " -cunihtf -utf8"
# Currently, everything after running biber fails. :-(
#	${BIBER} guide
#	tex '\def\filename{{guide}{idx}{4dx}{ind}} \input  idxmake.4ht'
#	${MAKEINDEX} -o guide.ind guide.4dx
#	${HTLATEX} guide "htFixes,html,1,next,index=3,fn-in,frames,mouseover,info"
#	${HTLATEX} guide "htFixes,html,1,next,index=3,fn-in,frames,mouseover,info"



# Totally non-tex4ht: Try pandoc? (start to collect arguments here, try "make pandoc")
# Ubuntu on Windows only has pandoc 1.12. Maybe V2 would be more complete? In any case, tabu or some other package seems to be a problem.
pandoc:
		pandoc -f latex -t plain guide.tex


# Hint on restoring initial view settings
# from https://stackoverflow.com/questions/25544002/command-line-tool-to-mark-pdf-to-open-in-single-page-view	
#guide_pdfmark.ps: Makefile
#		echo "[ /PageMode /UseOutlines  % Display bookmarks upon opening the doc\n\
#             %/PageMode /UseThumbs    % Display thumbnails upon opening the doc\n\
#              %/PageMode /FullScreen   % Open the document in fullscreen mode\n\
#              %/PageMode /None         % Display neither bookmarks nor thumbnails upon opening\n\
#              /Page 1                 % Open document with page 1\n\
#              %/View [ /XYZ null null null ]\n\
#                          % Go to specified page and retain same ... \n\
#                          % ... horizontal/vertical offset+zoom as current page\n\
#              /View [ /Fit ]           % Fit page to window\n\
#              %/View /FitB             % Fit visible part of page to window\n\
#              %/View [/FitH 220]       % Fit page width to window; 220 is distance ...\n\
#                                       % ... of page origin from top of window\n\
#                                         /DOCVIEW    pdfmark\n\
#              \n\
#              [ {Catalog} <<\n\
#               /ViewerPreferences<</DisplayDocTitle true>>\n\
#               %/PageLayout /SinglePage\n\
#               %/PageLayout /OneColumn\n\
#               /PageLayout /TwoPageRight\n\
#               %/PageLayout /TwoColumnLeft\n\
#               >>                        /PUT        pdfmark"\
#			 > $@


# Very hackish diagnostics. There are many ways to get a decent Linux-ish system even under Windows. 
# CygWin, MinGW and Git bash understand calling programs with .exe from the Windows environment. 
# Ubuntu needs .exe extension to be given explicitly. This makes the Makefile a bit ugly.
diag:
ifeq ($(SHELL),sh.exe)
	@echo Looks like plain WINDOWS command shell. 
else
 ifeq ($(findstring Git, $(SHELL)),Git)
	@echo INFO: We are in MinGW/git shell, right?
 else
  ifeq ($(findstring Microsoft, $(shell cat /proc/version 2>/dev/null)), Microsoft)
	@echo INFO: This looks like Ubuntu on Windows
  else
   ifeq ($(findstring CYGWIN, $(shell uname)),CYGWIN)
	@echo INFO: We are on Cygwin, right?
   else
    ifeq ($(findstring Darwin, $(shell uname)),Darwin)
	@echo INFO: We are on macOS \(Darwin\), right?
    else
	@echo I assume $(shell uname) is a valid environment. Please enhance this line.
    endif
   endif
  endif 
 endif 
endif
	@echo SHELL=${SHELL}
	@echo PDFLATEX=${PDFLATEX}
	@echo MAKEINDEX=${MAKEINDEX}
	@echo BIBER=${BIBER}
	@echo PDFTK=${PDFTK}
	@echo GS=${GS}
	@echo RM=${RM}
	@echo MV=${MV}
	@echo MAKE4HT=$(MAKE4HT)
	@echo EXTRACTBB=${EXTRACTBB}
