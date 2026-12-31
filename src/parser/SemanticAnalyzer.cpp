#include "SemanticAnalyzer.h"

#include <cassert>
#include <sstream>
#include "Scope.h"
#include "Types.h"
#include "CompileError.h"
#include "base/check.h"
#include "base/headers.h"
#include "parser/AST.h"
#include "parser/ASTVisitors.h"
#include "parser/BuildVisitors.h"
#include "parser/ByteCode.h"
#include "parser/CompilerUtils.h"
#include "parser/parserDefs.h"
using std::ostringstream;
using std::shared_ptr;
using std::unique_ptr;
using namespace ZScript;

////////////////////////////////////////////////////////////////
// SemanticAnalyzer

SemanticAnalyzer::SemanticAnalyzer(Program& program)
	: RegBaseVisitor(program), returnType(NULL)
{
	scope = &program.getScope();
	caseFile(program.getRoot());
	assert(dynamic_cast<RootScope*>(scope));

	// A constructor delegating to another needs a second, separately analyzed copy of the
	// other one (see Function::make_delegation_entry), so keep each constructor's
	// declaration from before its body is analyzed. Only a constructor of the same class
	// can be delegated to, so binding classes' constructors never are. A template
	// constructor isn't either (only its instantiations, see caseExprCall).
	for (UserClass* user_class : program.classes)
	{
		for (Function* ctor : user_class->getScope().getConstructors())
		{
			if (ctor->node && !ctor->isBinding() && !ctor->isTemplateSkip())
				pristine_ctor_nodes[ctor].reset(ctor->node->clone());
		}
	}

	// Analyze function internals.
	visitFunctionInternals(program);
}

void SemanticAnalyzer::analyzeFunctionInternals(Function& function)
{
	if(function.prototype) return; //Prototype functions have no internals to analyze!
	failure_temp = false;
	ASTFuncDecl* functionDecl = function.node;
	if (!functionDecl) return;
	auto extern_scope = function.getExternalScope();
	if(parsing_user_class == puc_construct
		|| parsing_user_class == puc_destruct
		|| (parsing_user_class == puc_funcs && !function.getFlag(FUNCFLAG_STATIC)))
	{
		UserClass* _class = function.getClass();
		DataType const* thisType = &_class->getNode()->type->resolve(*scope,this);
		DataType const* constType = thisType->getConstType();
		BuiltinVariable::create(*function.getInternalScope(), *constType, "this", this);
		// User-defined class functions don't push 'this' on the stack. But internal binding functions do. Blegh.
		if (!function.isBinding())
			function.getInternalScope()->stackDepth_--;
	}

	// Add the parameters to the scope.
	vector<ASTDataDecl*>& parameters = functionDecl->parameters.data();
	for (vector<ASTDataDecl*>::iterator it = parameters.begin();
	     it != parameters.end(); ++it)
	{
		ASTDataDecl& parameter = **it;
		DataType const& type = parameter.resolveType(scope, this);
		if (breakRecursion(parameter)) continue;
		function.paramDatum.push_back(Variable::create(*scope, parameter, type, this));
	}
	if(breakRecursion()) return;
	

	// If this is the script's run method, add "this" to the scope.
	if (isRun(function))
	{
		if (parameters.size() > 8)
			handleError(CompileError::Error(functionDecl, "The `run` function cannot have more than 8 parameters"));
	}

	// Evaluate the function block under its scope and return type.
	DataType const* oldReturnType = returnType;
	returnType = function.returnType;
	visit(functionDecl->block.get());
	returnType = oldReturnType;
}

void SemanticAnalyzer::caseFile(ASTFile& host, void*)
{
	ScopeReverter sr(&scope);
	assert(host.scope); //Scope must be made during registration
	scope = host.scope;
	RecursiveVisitor::caseFile(host);
}

void SemanticAnalyzer::caseSetOption(ASTSetOption& host, void*)
{
	if(host.registered()) return; //Skip if already handled
	// Recurse on elements.
	RecursiveVisitor::caseSetOption(host);
	if (breakRecursion(host)) return;

	// If the option name is "default", set the default option instead.
	if (host.name == "default")
	{
		CompileOptionSetting setting = host.getSetting(this, scope);
		if (!setting) return; // error
		scope->setDefaultOption(setting);
		return;
	}
	
	// Make sure the option is valid.
	if (!host.option.isValid())
	{
		handleError(CompileError::UnknownOption(&host, host.name));
		return;
	}

	// Set the option to the provided value.
	CompileOptionSetting setting = host.getSetting(this, scope);
	if (!setting) return; // error
	scope->setOption(host.option, setting);
}

void SemanticAnalyzer::caseUsing(ASTUsingDecl& host, void*)
{
	if(host.registered()) return; //Skip if already handled
	//Handle adding scope
	ASTExprIdentifier* iden = host.getIdentifier();
	Scope* temp = host.always ? getRoot(*scope) : scope;
	int32_t numMatches = temp->useNamespace(iden->components, iden->delimiters, iden->noUsing);
	if(numMatches > 1)
		handleError(CompileError::TooManyUsing(&host, iden->asString()));
	else if(!numMatches)
		handleError(CompileError::NoUsingMatch(&host, iden->asString()));
	else if(numMatches == -1)
		handleError(CompileError::DuplicateUsing(&host, iden->asString()));
}

// Statements

void SemanticAnalyzer::caseBlock(ASTBlock& host, void*)
{
	// Switch to block scope.
	if(!host.getScope())
	{
		host.setScope(scope->makeChild());
	}

	// Recurse.
	ScopeReverter sr(&scope);
	scope = host.getScope();
	RecursiveVisitor::caseBlock(host);
}

void SemanticAnalyzer::caseStmtIf(ASTStmtIf& host, void*)
{
	// Switch to block scope.
	if(!host.getScope())
		host.setScope(scope->makeChild());
	
	Scope* oldscope = scope;
	scope = host.getScope();

	if (host.isDecl() && !host.condition.get())
	{
		std::shared_ptr<ASTString> identifier(host.declaration->identifier.clone());
		host.condition = new ASTExprIdentifier(identifier, host.location);
	}
	
	while(ASTExprNot* ptr = dynamic_cast<ASTExprNot*>(host.condition.get()))
	{
		host.invert();
		host.condition.reset(ptr->operand.release());
	}
	
	// Recurse.
    RecursiveVisitor::caseStmtIf(host);
	
	// Restore scope.
	scope = oldscope;
    if (breakRecursion(host)) return;

	checkCast(*host.condition->getReadType(scope, this), DataType::UNTYPED, &host);
}

// A statement's else block is analyzed after leaving the statement's scope, so it can't
// see the statement's variables (ex: `if (Foo f = ...)`). But its object variables are
// only released after the else block runs, so the else block's own variables must not
// reuse their stack slots.
static void scopeElseBlockAfter(ASTStmt* else_stmt, Scope* parent, Scope* stmt_scope)
{
	auto else_block = dynamic_cast<ASTBlock*>(else_stmt);
	if (!else_block || else_block->getScope())
		return;

	auto data = stmt_scope->getLocalData();
	if (std::none_of(data.begin(), data.end(), [](Datum* datum) { return datum->type.isObject(); }))
		return;

	auto else_scope = static_cast<BasicScope*>(parent->makeChild());
	else_scope->stackDepth_ = stmt_scope->getLocalStackDepth();
	else_block->setScope(else_scope);
}

void SemanticAnalyzer::caseStmtIfElse(ASTStmtIfElse& host, void* param)
{
	caseStmtIf(host, param);
	if (breakRecursion(host)) return;
	scopeElseBlockAfter(host.elseStatement.get(), scope, host.getScope());
	visit(host.elseStatement.get(), param);
}

void SemanticAnalyzer::caseStmtSwitch(ASTStmtSwitch& host, void* param)
{
	bool found_int = false, found_str = false;
	for (vector<ASTSwitchCases*>::iterator it = host.cases.begin(); it != host.cases.end(); ++it)
	{
		ASTSwitchCases* cases = *it;
		if(cases->str_cases.size())
			found_str = true;
		if(cases->cases.size())
			found_int = true;
	}
	if(found_int && found_str) //Error
	{
		handleError(CompileError::MixedSwitch(&host));
		return;
	}
	else if(found_str)
	{
		host.isString = true;
		for (vector<ASTSwitchCases*>::iterator it = host.cases.begin(); it != host.cases.end(); ++it)
		{
			visit_vec((*it)->str_cases, param);
		}
	}
	
	RecursiveVisitor::caseStmtSwitch(host);
	if (breakRecursion(host)) return;
	
	checkCast(*host.key->getReadType(scope, this), host.isString ? static_cast<DataType const&>(*DataType::STRING) : DataType::FLOAT, &host);
}

void SemanticAnalyzer::caseRange(ASTRange& host, void*)
{
	RecursiveVisitor::caseRange(host);
	if(breakRecursion(host)) return;
	auto start = host.start->getCompileTimeValue(this, scope);
	auto end = host.end->getCompileTimeValue(this, scope);
	
	if(start && end) //constant ranges must be correctly oriented
	{
		auto start_incl = host.getStartVal(true, this, scope);
		auto end_incl = host.getEndVal(true, this, scope);
		char sc = (host.type & ASTRange::RANGE_L) ? '[' : '(';
		char ec = (host.type & ASTRange::RANGE_R) ? ']' : ')';
		if(*start > *end)
		{
			handleError(CompileError::RangeOrientation(&host, fmt::format("Left must be <= right {}{},{}{}", sc, *start, *end, ec).c_str()));
		}
		else if(*start_incl > *end_incl)
		{
			handleError(CompileError::RangeOrientation(&host, fmt::format("Range cannot be empty {}{},{}{}", sc, *start, *end, ec).c_str()));
		}
	}
}

void SemanticAnalyzer::caseStmtFor(ASTStmtFor& host, void*)
{
	//Use sub-scope
	{
		ScopeReverter sr(&scope);
		if(!host.getScope())
		{
			host.setScope(scope->makeChild());
		}
		scope = host.getScope();
		RecursiveVisitor::caseStmtFor(host);
		if (breakRecursion(host)) return;
	}

	checkCast(*host.test->getReadType(scope, this), DataType::UNTYPED, &host);
}
void SemanticAnalyzer::caseStmtForEach(ASTStmtForEach& host, void* param)
{
	//Use sub-scope
	{
		ScopeReverter sr(&scope);
		if(!host.getScope())
		{
			host.setScope(scope->makeChild());
		}
		scope = host.getScope();
		
		visit(host.arrExpr.get(), param);
		if (breakRecursion(host)) return;
		
		//Get the type of the array expr
		DataType const& arrtype = *host.arrExpr->getReadType(scope, this);
		DataTypeArray const* type_as_arr = dynamic_cast<DataTypeArray const*>(&arrtype);
		checkCast(arrtype, DataType::UNTYPED, &host);
		if (breakRecursion(host)) return;
		//Get the base type of this type
		DataType const& elemtype = type_as_arr ? type_as_arr->getElementType() : getNaiveType(arrtype, scope);
		
		//The array iter declaration
		ASTDataDecl* indxdecl = new ASTDataDecl(host.location);
		indxdecl->identifier = new ASTString("__LOOP_ITER", host.identifier->location);
		indxdecl->baseType = new ASTDataType(DataType::FLOAT, host.location);
		indxdecl->setFlag(ASTDataDecl::FL_HIDDEN);
		host.indxdecl = indxdecl;
		//The array holder declaration
		ASTDataDecl* arrdecl = new ASTDataDecl(host.location);
		arrdecl->identifier = new ASTString("__LOOP_ARR", host.identifier->location);
		arrdecl->setInitializer(host.arrExpr.clone());
		arrdecl->baseType = new ASTDataType(arrtype, host.location);
		arrdecl->setFlag(ASTDataDecl::FL_HIDDEN);
		host.arrdecl = arrdecl;
		//The data declaration
		ASTDataDecl* decl = new ASTDataDecl(host.location);
		decl->identifier = host.identifier;
		decl->baseType = new ASTDataType(elemtype, host.location);
		decl->baseType->constant_ = -1; // force to not be constant
		host.decl = decl;
		
		visit(host.indxdecl.get(), param);
		if (breakRecursion(host)) return;
		visit(host.arrdecl.get(), param);
		if (breakRecursion(host)) return;
		visit(host.decl.get(), param);
		if (breakRecursion(host)) return;
		
		visit(host.body.get(), param);
		if (breakRecursion(host)) return;
	}

	if(host.hasElse())
	{
		scopeElseBlockAfter(host.elseBlock.get(), scope, host.getScope());
		visit(host.elseBlock.get(), param);
	}
}

void SemanticAnalyzer::caseStmtRangeLoop(ASTStmtRangeLoop& host, void* param)
{
	if (!parse_annotations_loop(host)) return;
	//Use sub-scope
	{
		ScopeReverter sr(&scope);
		if(!host.getScope())
		{
			host.setScope(scope->makeChild());
		}
		scope = host.getScope();
		
		visit(host.type.get(), param);
		if (breakRecursion(host)) return;
		visit(host.range.get(), param);
		if (breakRecursion(host)) return;
		visit(host.increment.get(), param);
		if (breakRecursion(host)) return;
		
		//Get the type of the decl
		DataType const& dataty = host.type->resolve(*scope, this);
		checkCast(DataType::FLOAT, dataty, &host);
		if (breakRecursion(host)) return;
		
		//The data declaration
		ASTDataDecl* decl = new ASTDataDecl(host.location);
		decl->identifier = host.iden.release();
		decl->baseType = new ASTDataType(dataty, host.location);
		auto incrval = host.increment->getCompileTimeValue(this, scope);
		optional<int> declval;
		if(incrval) //If we know at compile-time what direction we are going, initialize the startval
		{
			if(*incrval > 0)
				declval = host.range->getStartVal(true, this, scope);
			else if(*incrval < 0)
				declval = host.range->getEndVal(true, this, scope);
			else declval = 0;
		}
		if(declval)
			decl->setInitializer(new ASTNumberLiteral(new ASTFloat(zslongToFix(*declval), host.location), host.location));
		decl->setFlag(ASTDataDecl::FL_FORCE_VAR|ASTDataDecl::FL_SKIP_EMPTY_INIT);
		host.decl = decl;
		
		visit(host.decl.get(), param);
		if (breakRecursion(host)) return;
		
		visit(host.body.get(), param);
		if (breakRecursion(host)) return;
	}

	if(host.hasElse())
		visit(host.elseBlock.get(), param);
}

void SemanticAnalyzer::caseStmtWhile(ASTStmtWhile& host, void*)
{
	while(ASTExprNot* ptr = dynamic_cast<ASTExprNot*>(host.test.get()))
	{
		host.invert();
		host.test.reset(ptr->operand.release());
	}
	RecursiveVisitor::caseStmtWhile(host);
	if (breakRecursion(host)) return;

	checkCast(*host.test->getReadType(scope, this), DataType::UNTYPED, &host);
}

void SemanticAnalyzer::caseStmtReturn(ASTStmtReturn& host, void*)
{
	if (*returnType != DataType::ZVOID)
		handleError(CompileError::FuncBadReturn(&host));
}

void SemanticAnalyzer::caseStmtReturnVal(ASTStmtReturnVal& host, void*)
{
    RecursiveVisitor::caseStmtReturnVal(host);
    if (breakRecursion(host)) return;

	checkCast(*host.value->getReadType(scope, this), *returnType, &host);
}

void SemanticAnalyzer::caseStmtBreak(ASTStmtBreak& host, void*)
{
    RecursiveVisitor::caseStmtBreak(host);
    if (breakRecursion(host)) return;

	if(host.count.get())
	{
		if(std::optional<int32_t> v = host.count->getCompileTimeValue(this, scope))
		{
			int32_t val = *v;
			if(val < 0)
			{
				handleError(CompileError::BreakBadCount(&host, val));
				val = 10000;
			}
			host.breakCount = size_t(val/10000);
		}
	}
}

void SemanticAnalyzer::caseStmtContinue(ASTStmtContinue &host, void *)
{
    RecursiveVisitor::caseStmtContinue(host);
    if (breakRecursion(host)) return;

	if(host.count.get())
	{
		if(std::optional<int32_t> v = host.count->getCompileTimeValue(this, scope))
		{
			int32_t val = *v;
			if(val < 0)
			{
				handleError(CompileError::BreakBadCount(&host, val));
				val = 10000;
			}
			host.contCount = size_t(val/10000);
		}
	}
}

// Declarations

void SemanticAnalyzer::caseDataTypeDef(ASTDataTypeDef& host, void*)
{
	if(host.registered()) return; //Skip if already handled
	// Resolve the base type under current scope.
	DataType const& type = host.type->resolve(*scope, this);
    if (breakRecursion(*host.type.get())) return;
	if (!type.isResolved())
	{
		handleError(CompileError::UnresolvedType(&host, type.getName()));
		return;
	}

	// Add type to the current scope under its new name.
	if(!scope->addDataType(host.name, &type, &host))
	{
		unique_ptr<ASTExprIdentifier> temp(new ASTExprIdentifier(host.name, host.location));
		DataType const* originalType = lookupDataType(*scope, *temp, this, true);
		if (breakRecursion(host) || !originalType || (*originalType != type))
			handleError(
				CompileError::RedefDataType(
					&host, host.name));
		temp.reset();
		return;
	}
}

void SemanticAnalyzer::caseCustomDataTypeDef(ASTCustomDataTypeDef& host, void*)
{
	if(host.registered()) return; //Skip if already handled
	if(!host.type)
	{
		//Don't allow use of a name that already exists
		unique_ptr<ASTExprIdentifier> temp(new ASTExprIdentifier(host.name, host.location));
		if(lookupDataType(*scope, *temp, this, true))
		{
			handleError(
				CompileError::RedefDataType(
					&host, host.name));
			temp.reset();
			return;
		}
		temp.reset();
		
		//Construct a new constant type
		DataTypeCustomConst* newConstType = new DataTypeCustomConst("const " + host.name);
		newConstType->setSource(&host);
		//Construct the base type
		DataTypeCustom* newBaseType = new DataTypeCustom(host.name, newConstType, nullptr, newConstType->getCustomId());
		newBaseType->setSource(&host);
		
		//Set the type to the base type
		host.type.reset(new ASTDataType(newBaseType, host.location));
		//Set the enum type to the const type
		host.definition->baseType.reset(new ASTDataType(newConstType, host.location));
		
		DataType::addCustom(newBaseType);
		
		//This call should never fail, because of the error check above.
		scope->addDataType(host.name, newBaseType, &host);
		if (breakRecursion(*host.type.get())) return;
	}
	RecursiveVisitor::caseCustomDataTypeDef(host);
}

void SemanticAnalyzer::caseScriptTypeDef(ASTScriptTypeDef& host, void*)
{
	if(host.registered()) return; //Skip if already handled
	// Resolve the base type under current scope.
	ParserScriptType type = resolveScriptType(*host.oldType, *scope);
	if (!type.isValid())
	{
		handleError(
			CompileError::UnresolvedScriptType(&host, host.oldType->name));
		return;
	}

	// Add type to the current scope under its new name.
	if (!scope->addScriptType(host.newName, type, &host))
	{
		ParserScriptType originalType = lookupScriptType(*scope, host.newName);
		if (originalType != type)
			handleError(
				CompileError::RedefScriptType(
					&host, host.newName, originalType.getName()));
		return;
	}
}

void SemanticAnalyzer::caseDataDeclList(ASTDataDeclList& host, void*)
{
	if(!host.registered())  //Handle initial setup
	{
		// Resolve the base type.
		DataType const* baseType = &host.baseType->resolve(*scope, this);
		if (breakRecursion(*host.baseType.get())) return;
		if (!host.baseType->wasResolved())
		{
			handleError(CompileError::UnresolvedType(&host, baseType->getName()));
			return;
		}
		
		// Don't allow void type.
		if (baseType->isVoid())
		{
			handleError(CompileError::BadVarType(&host, host.asString(), baseType->getName()));
			return;
		}
		
		if (baseType->isAuto() && host.getDeclarations().size() > 1)
		{
			handleError(CompileError::GroupAuto(&host));
			return;
		}
		
		if (!parse_annotations_data(host))
			return;
	}
	// Recurse on list contents.
	visit_vec(host.getDeclarations());
}

void SemanticAnalyzer::caseDataDecl(ASTDataDecl& host, void*)
{
	// First do standard recursing.
	RecursiveVisitor::caseDataDecl(host);
	if (breakRecursion(host)) return;

	// Then resolve the type.
	DataType const* type = host.resolve_ornull(scope, this);
	if (breakRecursion(host)) return;
	auto* list = host.list;
	if(!host.registered())  //Handle initial setup
	{
		if (!type->isResolved())
		{
			handleError(CompileError::UnresolvedType(&host, type->getName()));
			return;
		}
		
		handle_data_decl_registry(host);
		if (breakRecursion(host)) return;
		type = host.resolve_ornull(scope, this);
	}
	
	//Handle typechecking regardless of registration
	// Check the initializer.
	if (auto* initializer = host.getInitializer())
	{
		// Make sure we can cast the initializer to the type.
		DataType const& initType = *initializer->getReadType(scope, this);
		DataType const& enumType = DataType::CFLOAT;

		checkCast(initType, (list && list->isEnum()) ? enumType : *type, &host);
		if (breakRecursion(host)) return;

		checkUntrackedObject(&host, *type, *initializer);
		if (breakRecursion(host)) return;
	}	
}

void SemanticAnalyzer::caseDataDeclExtraArray(
		ASTDataDeclExtraArray& host, void*)
{
	if(host.registered()) return; //Skip if already handled
	// Type Check size expressions.
	RecursiveVisitor::caseDataDeclExtraArray(host);
	if (breakRecursion(host)) return;
	
	// Iterate over sizes.
	for (vector<ASTExpr*>::const_iterator it = host.dimensions.begin();
		 it != host.dimensions.end(); ++it)
	{
		ASTExpr& size = **it;

		// Make sure each size can cast to float.
		if (!size.getReadType(scope, this)->canCastTo(DataType::FLOAT, *scope))
		{
			handleError(CompileError::NonIntegerArraySize(&host));
			return;
		}

		// Make sure that the size is constant.
		if (!size.getCompileTimeValue(this, scope))
		{
			handleError(CompileError::ExprNotConstant(&host));
			return;
		}
		
		if(std::optional<int32_t> theSize = size.getCompileTimeValue(this, scope))
		{
			if(*theSize % 10000)
			{
				handleError(CompileError::ArrayDecimal(&host));
			}
			theSize = (*theSize / 10000);
			if(*theSize < 0 || *theSize > 214748)
			{
				handleError(CompileError::ArrayInvalidSize(&host));
				return;
			}
		}
	}
}

void SemanticAnalyzer::caseFuncDecl(ASTFuncDecl& host, void* param)
{
	if(host.registered()) return; //Skip if already handled
	
	ScopeReverter sr(&scope);
	
	bool templated = !host.templates.empty();
	if(host.parentScope)
		scope = host.parentScope;
	else
	{
		if(host.identifier->components.size() > 1)
		{
			ASTExprIdentifier const& id = *(host.identifier);
			
			vector<string> scopeNames(id.components.begin(), id.components.end() - 1);
			vector<string> scopeDelimiters(id.delimiters.begin(), id.delimiters.end());
			host.parentScope = lookupScope(*scope, scopeNames, scopeDelimiters, id.noUsing, host, this);
			if(!host.parentScope)
			{
				string scopeName = "";
				vector<string>::const_iterator del = scopeDelimiters.begin();
				for (vector<string>::const_iterator it = scopeNames.begin();
				   it != scopeNames.end();
				   ++it,++del)
				{
					scopeName = scopeName + *it + *del;
				}
				handleError(CompileError::NoScopeFound(&host, scopeName.c_str()));
				return;
			}
			scope = host.parentScope;
		}
		else host.parentScope = scope;
		// Add an extra anonymous scope, used by templates
		host.parentScope = scope = scope->makeChild();
	}
	Scope* extern_scope = scope;
	Scope* func_lives_in = scope->getParent();
	
	
	if(host.getFlag(FUNCFLAG_INVALID))
	{
		handleError(CompileError::BadFuncModifiers(&host, host.invalidMsg));
		return;
	}
	/* This option is being disabled for now, as inlining of user functions is being disabled -V
	if(*lookupOption(*scope, CompileOption::OPT_FORCE_INLINE)
		&& !host.isRun())
	{
		host.setFlag(FUNCFLAG_INLINE);
	}*/
	
	if(templated && host.template_types.empty())
	{
		for(auto& ptr : host.templates)
		{
			string const& name = ptr->getValue();
			host.template_types.emplace_back(DataTypeTemplate::create(name));
			scope->addDataType(name, host.template_types.back().get(), nullptr);
		}
		host.param_template = host.parameters; //copy the pre-initialized params
	}

	// Member functions of a templated class implicitly take the class's template
	// types. They are bound from the receiver's type at each call site, rather
	// than inferred from arguments (see lookupClassFuncs).
	if (ClassScope* c_scope = scope->getClassScope())
	{
		UserClass& containing_class = c_scope->user_class;
		if (!containing_class.template_types.empty())
		{
			if (templated)
			{
				handleError(CompileError::BadInternal(&host, "Functions of a template class cannot have their own template parameters"));
				return;
			}
			if (host.template_types.empty())
				host.template_types = containing_class.template_types;
		}
	}
	
	// Resolve the return type under current scope.
	DataType const& returnType = host.returnType->resolve(*scope, this);
	if (breakRecursion(*host.returnType.get())) return;
	if (!returnType.isResolved())
	{
		handleError(
				CompileError::UnresolvedType(&host, returnType.getName()));
		return;
	}
	if(returnType.isAuto())
	{
		handleError(CompileError::BadReturnType(&host, returnType.getName()));
		return;
	}

	// Gather the parameter types.
	vector<DataType const*> paramTypes;
	vector<ASTDataDecl*> const& params = host.parameters.data();
	vector<shared_ptr<const string>> paramNames;
	for (vector<ASTDataDecl*>::const_iterator it = params.begin();
		 it != params.end(); ++it)
	{
		ASTDataDecl& decl = **it;

		// Resolve the parameter type under current scope.
		DataType const& type = decl.resolveType(scope, this);
		if (breakRecursion(decl)) return;
		if (!type.isResolved())
		{
			handleError(CompileError::UnresolvedType(&decl, type.getName()));
			return;
		}

		// Don't allow void/auto params.
		if (type.isVoid() || type.isAuto())
		{
			handleError(CompileError::FunctionBadParamType(&decl, decl.getName(), type.getName()));
			return;
		}
		paramNames.emplace_back(new string(decl.getName()));
		paramTypes.push_back(&type);
	}
	if(host.getFlag(FUNCFLAG_VARARGS) && !paramTypes.back()->isArray())
	{
		handleError(CompileError::BadVArgType(&host, paramTypes.back()->getName()));
		return;
	}
	if(host.prototype)
	{
		//Check the default return
		visit(host.defaultReturn.get());
		if(breakRecursion(host.defaultReturn.get())) return;
		
		DataType const& defValType = *host.defaultReturn->getReadType(scope, this);
		if(!defValType.isResolved())
		{
			handleError(CompileError::UnresolvedType(&host, defValType.getName()));
			return;
		}
		//Check type validity of default return
		if((*(host.defaultReturn->getCompileTimeValue(this, scope)) == 0) &&
			(defValType == DataType::CUNTYPED || defValType == DataType::UNTYPED))
		{
			//Default is null; don't check casting, as null needs to be valid even for things
			//that untyped does not normally cast to, such as VOID! -V
		}
		else checkCast(defValType, returnType, &host);
	}
	
	if(breakRecursion(host)) return;
	visit_vec(host.optparams, param);
	if(breakRecursion(host)) return;
	
	auto parcnt = paramTypes.size() - host.optparams.size();
	for(auto it = host.optparams.begin(); it != host.optparams.end() && parcnt < paramTypes.size(); ++it, ++parcnt)
	{
		DataType const* getType = (*it)->getReadType(scope, this);
		// A template-typed default is checked against the bound type at each call.
		if(getType && !paramTypes[parcnt]->isTemplate())
			checkCast(*getType, *paramTypes[parcnt], *it);
		if(breakRecursion(host)) return;
	}
	if(breakRecursion(host)) return;

	// Add the function to the scope.
	Function* function = func_lives_in->addFunction(
			&returnType, host.getName(), paramTypes, paramNames, host.getFlags(), &host, this, extern_scope);
	host.func = function;

	if(breakRecursion(host)) return;
	if (!function)
		return;

	function->node = &host;
}

void SemanticAnalyzer::caseScript(ASTScript& host, void* param)
{
	if (!parse_annotations_script(host))
		return;
	if(!host.script)
	{
		host.script = program.addScript(host, *scope, this);
		if (breakRecursion(host)) return;
	}
	Script& script = *host.script;
	string name = script.getName();
	scope = &script.getScope();
	
	std::string typeName = script.getType().getName();
	if (typeName == "generic")
		typeName = "genericdata";
	auto klass = program.getClass(typeName);
	if (klass)
	{
		auto t = klass->getType()->getConstType();
		// Create at the script-scope as a nonstatic var
		// Hardcode the script ID to '0'- user-declared vars start counting from '1'
		// Any nonstatic functions in the script can access 'this'
		BuiltinVariable::create(*scope, *t, "this", this, SCRIPT_INST_VARS(0));
	}
	
	RecursiveVisitor::caseScript(host, param);
	// Processing of instance vars is deferred until here
	// This makes sure they are all added and sorted consistently by their location
	// Note that this does not occur in RegistrationVisitor, only SemanticAnalyzer
	script.process_instance_vars(this);
	
	scope = scope->getParent();
	
	std::optional<int32_t> init_weight = script.getInitWeight();
	if(init_weight && script.getType() != ParserScriptType::global)
	{
		handleError(CompileError::BadAnnotation(&host, "InitScript", "Only scripts of type 'global' can be InitScripts!"));
		return;
	}
	
	if(script.getType() == ParserScriptType::untyped) return;
	
	// Check for a valid run function.
	// Always run this, to ensure it is correct after all registration phase.
	vector<Function*> possibleRuns = script.getScope().getLocalFunctions("run");
	if (possibleRuns.size() == 0)
	{
		handleError(CompileError::ScriptNoRun(&host, name, "run"));
		return;
	}
	if (possibleRuns.size() > 1)
	{
		handleError(CompileError::TooManyRun(&host, name, "run"));
		return;
	}
	Function* runfunc = possibleRuns[0];
	AST* node = &host;
	if (runfunc->node)
		node = runfunc->node;
	if (*runfunc->returnType != DataType::ZVOID)
	{
		handleError(CompileError::ScriptRunNotVoid(node, name, "run"));
		return;
	}
	if (runfunc->getFlag(FUNCFLAG_STATIC))
	{
		handleError(CompileError::Error(node, "void run() functions cannot be static."));
		return;
	}
	script.setRun(possibleRuns[0]);
}

void SemanticAnalyzer::caseClass(ASTClass& host, void* param)
{
	// If registration couldn't find this class's @extends parent, the class was
	// left unregistered for this pass. Register it now so that it has a type, and
	// then report the missing parent.
	bool missing_parent = false;
	if (!host.user_class)
	{
		UserClass* base_class = nullptr;
		missing_parent = !resolve_extends(host, base_class, false);
		host.user_class = program.addClass(host, *scope, base_class, this);
		if (!host.user_class) return;
	}
	UserClass& user_class = *host.user_class;
	if (breakRecursion(host)) return;
	string name = user_class.getName();

	if(!host.type)
	{
		create_class_type(host, user_class);
		if (breakRecursion(*host.type.get())) return;
	}

	if (missing_parent)
	{
		UserClass* base_class = nullptr;
		resolve_extends(host, base_class, true);
		return;
	}
	
	// Register class template parameters, if registration didn't already.
	// (See the matching block in RegistrationVisitor::caseClass.)
	if (!host.templates.empty() && user_class.template_types.empty())
	{
		if (user_class.internalRefVarString.empty())
		{
			handleError(CompileError::BadInternal(&host, "Class template parameters are only supported for internal classes"));
			return;
		}

		for (size_t q = 0; q < host.templates.size(); ++q)
		{
			string const& templ_name = host.templates[q]->getValue();
			user_class.template_types.emplace_back(DataTypeTemplate::create(templ_name));
			user_class.getScope().addDataType(templ_name, user_class.template_types.back().get(), nullptr);
		}
	}

	// Recurse on user_class elements with its scope.
	{
		ScopeReverter sr(&scope);
		scope = &user_class.getScope();
		RecursiveVisitor::caseClass(host,param);
	}

	if (breakRecursion(host)) return;
	//
	if(!host.constructors.size())
	{
		ASTFuncDecl* defcon = new ASTFuncDecl(host.identifier->location);
		std::shared_ptr<ASTString> identifier(host.identifier.clone());
		ASTExprIdentifier* iden = new ASTExprIdentifier(identifier, host.location);
		defcon->identifier = iden;
		defcon->doc_comment = host.doc_comment;
		defcon->defaultReturn = new ASTExprConst(new ASTExprCast(
				new ASTDataType(DataType::CUNTYPED, host.location),
				new ASTNumberLiteral(new ASTFloat(0, 0, host.location), host.location), host.location
			), host.location);
		defcon->returnType.reset(new ASTDataType(user_class.getType(), host.location));
		defcon->setFlag(FUNCFLAG_CONSTRUCTOR|FUNCFLAG_CLASSFUNC);
		host.constructors.push_back(defcon);
		//Re-visit the constructors now
		parsing_user_class = puc_construct;
		scope = &user_class.getScope();
		block_visit_vec(host.constructors, param);
		scope = scope->getParent();
		parsing_user_class = puc_none;

		// Add function code.
		Function& func = *defcon->func;
		std::vector<std::shared_ptr<Opcode>> code;

		ClassScope* cscope = func.getInternalScope()->getClassScope();
		UserClass& user_class = cscope->user_class;
		vector<Function*> destr = cscope->getDestructor();
		Function* destructor = destr.size() == 1 ? destr.at(0) : nullptr;
		if(destructor && !destructor->isNil())
		{
			Function* destructor = destr[0];
			addOpcode2(code, new OSetImmediateLabel(new VarArgument(EXP1),
				new LabelArgument(destructor->getLabel(), true)));
		}
		else addOpcode2(code, new OSetImmediate(new VarArgument(EXP1),
			new LiteralArgument(0)));
		addOpcode2(code, new OPushRegister(new VarArgument(CLASS_THISKEY)));
		addOpcode2(code, new OConstructClass(new VarArgument(EXP1),
			new VectorArgument(user_class.members)));
		std::vector<int> object_indices;
		for (auto&& member : user_class.getScope().getClassData())
		{
			auto& type = member.second->getNode()->resolveType(scope, nullptr);
			if (type.isObject())
			{
				object_indices.push_back(member.second->getIndex());

				script_object_type object_type;
				if (type.isArray())
					object_type = static_cast<const DataTypeArray*>(&type)->getElementType().getScriptObjectTypeId();
				else
					object_type = type.getScriptObjectTypeId();
				object_indices.push_back((int)object_type);
			}
		}
		if (!object_indices.empty())
			addOpcode2(code, new OMarkTypeClass(new VectorArgument(object_indices)));
		addOpcode2(code, new OPopRegister(new VarArgument(CLASS_THISKEY)));

		defcon->func->giveCode(code);
	}
	else for (auto it = host.constructors.cbegin();
		 it != host.constructors.cend(); ++it)
	{
		ASTFuncDecl const* func = *it;
		if(func->getName().compare(name)) //mismatch name
		{
			handleError(CompileError::NameMismatchC(&host, func->getName().c_str(), name.c_str()));
			return;
		}
	}
	if(ASTFuncDecl const* func = host.destructor.get())
	{
		if(func->getName().compare(name)) //mismatch name
		{
			handleError(CompileError::NameMismatchD(&host, func->getName().c_str(), name.c_str()));
			return;
		}
		if(func->parameters.size()) //Destructor must have no params
		{
			handleError(CompileError::DestructorParam(&host, name.c_str()));
			return;
		}
	}
}

void SemanticAnalyzer::caseNamespace(ASTNamespace& host, void*)
{
	if (!host.namesp)
		return;
	assert(host.namesp); //Scope must be made during registration
	Scope* temp = scope;
	scope = &host.namesp->getScope();
	{
		ScopeReverter options_reverter(&scope->lexical_options_scope);
		if (host.options_scope)
			scope->lexical_options_scope = host.options_scope;
		RecursiveVisitor::caseNamespace(host);
	}
	scope = temp;
}

void SemanticAnalyzer::caseImportDecl(ASTImportDecl& host, void*)
{
	if (getRoot(*scope)->checkImport(&host, this))
	{
		RecursiveVisitor::caseImportDecl(host);
	}
}
void SemanticAnalyzer::caseIncludePath(ASTIncludePath&, void*)
{}

void SemanticAnalyzer::caseImportCondDecl(ASTImportCondDecl& host, void* param)
{
	RecursiveVisitor::caseImportCondDecl(host, param);
}

extern vector<BasicCompileError> casserts;
extern bool delay_asserts;
void SemanticAnalyzer::caseAssert(ASTAssert& host, void* param)
{
	visit(host.expr.get(), param);
    if (breakRecursion(host)) return;
	int32_t val = *(host.expr->getCompileTimeValue(this, scope));
	if(val == 0)
	{
		ASTString* str = host.msg.get();
		CompileError cassert = str
			? CompileError::AssertFail(&host, str->getValue().c_str())
			: CompileError::AssertFail(&host, "");
		if(delay_asserts)
			casserts.emplace_back(cassert);
		else handleError(cassert);
	}
}

// Expressions

void SemanticAnalyzer::caseExprConst(ASTExprConst& host, void*)
{
	RecursiveVisitor::caseExprConst(host);
	if (breakRecursion(host)) return;

	if (!host.getCompileTimeValue(this, scope))
	{
		handleError(CompileError::ExprNotConstant(&host));
		return;
	}
}

void SemanticAnalyzer::caseVarInitializer(ASTExprVarInitializer& host, void*)
{
	RecursiveVisitor::caseExprConst(host);
	if (breakRecursion(host)) return;
	if (!scope->in_static_init) return; //Only require constant initializer if static var.
	if (!host.valueIsArray(scope, this) && !host.getCompileTimeValue(this, scope))
	{
		handleError(CompileError::ExprNotConstant(&host));
		return;
	}
}

// The garbage collector doesn't know about an object stored in a variable of some other type, so the
// object could be deleted while the variable still refers to it. This only looks at direct stores:
// not at arguments and return values, which usually don't outlive some other reference.
void SemanticAnalyzer::checkUntrackedObject(AST* host, DataType const& target, ASTExpr& value, bool is_array_element)
{
	int option = *lookupOption(*scope, CompileOption::OPT_ON_UNTRACKED_OBJECT) / 10000;
	if (option == 0)
		return;

	// A bool can't refer to an object, so it must only be for checking for null.
	if (target.isObject() || target.isBool())
		return;

	DataType const* type = value.getReadType(scope, this);
	if (!type)
		return;

	// Untyped arrays keep track of which of their elements are objects.
	if (is_array_element && target.isUntyped() && type->isObject())
		return;

	// LEGACY_ARRAYS handles these.
	if (!type->canCastTo(target, false))
		return;

	// Casting to another type doesn't make the object tracked.
	ASTExpr* expr = &value;
	while (!type->isObject())
	{
		auto cast = dynamic_cast<ASTExprCast*>(expr);
		if (!cast)
			return;

		expr = cast->operand.get();
		type = expr->getReadType(scope, this);
		if (!type)
			return;
	}

	std::string message = fmt::format("Storing a '{}' as '{}' does not keep it alive, so it may be deleted while still in use",
		type->getName(), target.getName());
	if (option == 2)
		handleError(CompileError::Error(host, message));
	else
		handleError(CompileError::Warn(host, message));
}

void SemanticAnalyzer::caseExprAssign(ASTExprAssign& host, void*)
{
	visit(host.left.get(), paramWrite);
	if (breakRecursion(host)) return;
	
	visit(host.right.get(), paramRead);
	if (breakRecursion(host)) return;	

    DataType const* rtype = host.right->getReadType(scope, this);
	if (!rtype)
	{
		handleError(
			CompileError::NoReadType(
				host.right.get(), host.right->asString()));
		return;
	}
    
	DataType const* ltype = host.left->getWriteType(scope, this);
	if (!ltype)
	{
		handleError(
			CompileError::NoWriteType(
				host.left.get(), host.left->asString()));
		return;
	}
	
	checkCast(*rtype, *ltype, &host);
	if (breakRecursion(host)) return;	

	checkUntrackedObject(&host, *ltype, *host.right, host.left->isTypeIndex());
	if (breakRecursion(host)) return;

	if (ltype->isConstant())
		handleError(CompileError::LValConst(&host, host.left->asString()));
	if (breakRecursion(host)) return;	
}

void SemanticAnalyzer::caseExprIdentifier(ASTExprIdentifier& host, void*)
{
	if(host.binding) return; //Skip if already handled
	// Bind to named variable.
	bool trimmed = false;
	host.binding = lookupDatum(*scope, host, this, &trimmed);
	if (parsing_user_class > puc_vars)
	{
		bool class_bind = host.components.size() == 1;
		if (class_bind && host.binding)
		{
			for(Scope* current = &host.binding->scope; current; current = current->getParent())
			{
				if(current->isClass())
				{
					class_bind = false;
					break;
				}
			}
		}
		if (class_bind)
		{
			if(UserClassVar* var = lookupClassVars(*scope, host, this))
				host.binding = var;
		}
	}
	if (!host.binding)
	{
		if (trimmed)
			handleError(CompileError::VarNotStatic(&host, host.asString()));
		else
			handleError(CompileError::VarUndeclared(&host, host.asString()));
		return;
	}
}

void SemanticAnalyzer::caseExprArrow(ASTExprArrow& host, void* param)
{
    // Recurse on left.
	visit(host.left.get());
    if (breakRecursion(host)) return;

	if (host.index)
	{
		visit(host.index.get());
        if (breakRecursion(host)) return;

        checkCast(*host.index->getReadType(scope, this), DataType::FLOAT,
                  host.index.get());
        if (breakRecursion(host)) return;
    }

	// Grab the left side's class.
	DataType const& base_ltype = *host.left->getReadType(scope, this);
	bool is_internal = false;
	if(UserClass* user_class = base_ltype.getUsrClass())
	{
		ClassScope* cscope = &user_class->getScope();
		if(UserClassVar* dat = cscope->getClassVar(host.right->getValue()); dat && dat->is_internal)
		{
			host.u_datum = dat;
			is_internal = true;
		}
		else if (dat)
		{
			host.rtype = &dat->type;
			if(!dat->type.isConstant())
				host.wtype = &dat->type;
			host.u_datum = dat;
		}
		else if(!host.iscall)
			handleError(CompileError::ArrowNoVar(
				&host,
				host.right->getValue(),
				user_class->getName().c_str()));

		if (!is_internal)
			return;
	}
    DataTypeCustom const* leftType =
		dynamic_cast<DataTypeCustom const*>(&getNaiveType(base_ltype, scope));
    if (!leftType)
	{
		handleError(CompileError::ArrowNotPointer(&host));
        return;
	}
	host.leftClass = leftType->getUsrClass();

	if (!host.leftClass)
	{
		handleError(CompileError::ArrowNotPointer(&host));
		return;
	}

	// Accessors of a class template take the plain class (ex: `stack<int>` uses
	// the `stack` getters).
	DataTypeCustom const* receiverType = leftType;
	if (auto base = leftType->getBaseTemplate())
		receiverType = leftType->isConstant() ? static_cast<DataTypeCustom const*>(base->getConstType()) : base;
	
	// Find read function.
	if (!param || param == paramRead || param == paramReadWrite)
	{
		Function* reader;
		if (host.index)
		{
			auto fns = lookupFunctions(host.leftClass->getScope(), host.right->getValue(), {receiverType, &DataType::FLOAT}, true, true, false, scope);
			reader = fns.size() ? fns[0] : nullptr;
		}
		else
		{
			reader = lookupGetter(host.leftClass->getScope(), host.right->getValue());
		}

		host.readFunction = reader;
		if (!host.readFunction)
		{
			handleError(
					CompileError::ArrowNoVar(
							&host,
							host.right->getValue() + (host.index ? "[]" : ""),
							leftType->getName().c_str()));
			return;
		}
		
		vector<DataType const*>& paramTypes = host.readFunction->paramTypes;
		if (paramTypes.size() != (host.index ? 2 : 1) || !receiverType->canCastTo(*paramTypes[0]))
		{
			handleError(
					CompileError::ArrowNoVar(
							&host,
							host.right->getValue() + (host.index ? "[]" : ""),
							leftType->getName().c_str()));
			return;
		}
		
		deprecWarn(host.readFunction, &host, "Variable", leftType->getName() + "->" + host.right->getValue());
	}

	// Find write function.
	if (param == paramWrite || param == paramReadWrite)
	{
		Function* writer;
		if (host.index)
		{
			auto fns = lookupFunctions(host.leftClass->getScope(), host.right->getValue(), {receiverType, &DataType::FLOAT, &DataType::UNTYPED}, true, true, false, scope);
			writer = fns.size() ? fns[0] : nullptr;
		}
		else
		{
			writer = lookupSetter(host.leftClass->getScope(), host.right->getValue());
		}

		host.writeFunction = writer;
		if (!host.writeFunction)
		{
			handleError(
					CompileError::ArrowNoVar(
							&host,
							host.right->getValue() + (host.index ? "[]" : ""),
							leftType->getName().c_str()));
			return;
		}

		vector<DataType const*>& paramTypes = host.writeFunction->paramTypes;
		if (paramTypes.size() != (host.index ? 3 : 2) || !receiverType->canCastTo(*paramTypes[0]))
		{
			handleError(
					CompileError::ArrowNoVar(
							&host,
							host.right->getValue() + (host.index ? "[]" : ""),
							leftType->getName().c_str()));
			return;
		}

		if(host.writeFunction->getFlag(FUNCFLAG_READ_ONLY))
			handleError(CompileError::ReadOnly(&host, fmt::format("{}->{}{}",
				leftType->getName().c_str(), host.right->getValue(), (host.index ? "[]" : ""))));
	
		deprecWarn(host.writeFunction, &host, "Variable", leftType->getName() + "->" + host.right->getValue());
	}
}

void SemanticAnalyzer::caseExprIndex(ASTExprIndex& host, void* param)
{
	bool did_array = false;
	// Arrow handles its own indexing.
	if (host.array->isTypeArrow())
	{
		ASTExprArrow* arrow = static_cast<ASTExprArrow*>(host.array.get());
		if (!arrow->isTypeArrowUsrClass())
		{
			arrow->index = host.index;
			visit(host.array.get(), param);
			did_array = true;
		}
	}
	if(!did_array)
		visit(host.array.get(), param);
	if (breakRecursion(host)) return;
	
	if(!(host.array->isTypeArrow()))
	{
		DataType const* readty = host.array->getReadType(scope,this);
		DataType const* writety = host.array->getWriteType(scope,this);
		auto ty = readty ? readty : writety;
		if(!ty || !(ty->isArray() || ty->isUntyped()))
		{
			std::string type_name = ty ? ty->getName() : "??";
			checkDeprecatedFeature(&host, fmt::format("Arrays should be explicitly typed - change `{}` to `{}[]`", type_name, type_name), CompileOption::OPT_LEGACY_ARRAYS);
		}
	}

	// The index must be a number.
	if (host.index)
	{
		visit(host.index.get(), paramRead); //only READ the index!
		if (breakRecursion(host)) return;
		checkCast(*host.index->getReadType(scope, this), DataType::FLOAT,
				  host.index.get());
		if (breakRecursion(host)) return;
	}
}

void SemanticAnalyzer::caseExprCall(ASTExprCall& host, void* param)
{
	// Cast left.
	ASTExprArrow* arrow = NULL;
	if (host.left->isTypeArrow())
	{
		arrow = static_cast<ASTExprArrow*>(host.left.get());
		arrow->iscall = true;
	}
	ASTExprIdentifier* identifier = NULL;
	if (host.left->isTypeIdentifier())
		identifier = static_cast<ASTExprIdentifier*>(host.left.get());
	
	// Don't visit left for identifier, since we don't want to bind to a
	// variable.
	if (!identifier)
	{
		visit(host.left.get(), paramNone);
		if (breakRecursion(host)) return;
	}

	visit_vec(host.parameters);
	if (breakRecursion(host)) return;
	
	if(host.binding)
		return; //already resolved

	UserClass* user_class = nullptr;
	DataType const* receiver_type = nullptr;
	// Gather parameter types.
	vector<DataType const*> parameterTypes;
	if (arrow)
	{
		DataType const* arrtype = arrow->left->getReadType(scope, this);
		assert(arrtype);
		if((user_class = arrtype->getUsrClass()))
			receiver_type = arrtype;
		else parameterTypes.push_back(arrtype);
	}
	for (vector<ASTExpr*>::const_iterator it = host.parameters.begin();
		 it != host.parameters.end(); ++it)
		parameterTypes.push_back((*it)->getReadType(scope, this));

	bool static_trimmed = false;
	Function::instantiation_refused = std::nullopt;
	// Grab functions with the proper name, and matching parameter types
	vector<Function*> functions;
	if(identifier)
	{
		if(host.isConstructor())
		{
			user_class = lookupClass(*scope, identifier->components, identifier->delimiters, identifier->noUsing);
			if(!user_class)
			{
				handleError(CompileError::NoClass(&host, identifier->asString()));
				return;
			}
			// An explicit template argument, ex `new stack<int>()`.
			if (host.ctor_type_arg)
			{
				if (user_class->template_types.empty())
				{
					handleError(CompileError::BadInternal(&host, fmt::format("Class \"{}\" is not a template class", identifier->asString())));
					return;
				}
				DataType const& arg = host.ctor_type_arg->resolve(*scope, this);
				if (breakRecursion(*host.ctor_type_arg)) return;
				if (!arg.isResolved())
				{
					handleError(CompileError::UnresolvedType(&host, arg.getName()));
					return;
				}
				receiver_type = user_class->getTemplateInstance(arg.isConstant() ? arg.getMutType() : &arg);
			}
			functions = lookupConstructors(*user_class, parameterTypes, scope, receiver_type);
		}
		else
		{
			if(identifier->components.size() == 1 && parsing_user_class > puc_vars)
			{
				user_class = &scope->getClassScope()->user_class;
				if(parsing_user_class == puc_construct && identifier->components[0] == user_class->getName())
					functions = lookupConstructors(*user_class, parameterTypes, scope);
				if(!functions.size())
					functions = lookupFunctions(*scope, identifier->components[0], parameterTypes, identifier->noUsing, true, false, scope, &static_trimmed);
			}
			if(!functions.size())
				functions = lookupFunctions(*scope, identifier->components, identifier->delimiters, parameterTypes, identifier->noUsing, false, false, scope, &static_trimmed);
		}
	}
	else if(user_class)
	{
		functions = lookupClassFuncs(*user_class, arrow->right->getValue(), parameterTypes, scope, false, receiver_type);
	}
	else functions = lookupFunctions(arrow->leftClass->getScope(), arrow->right->getValue(), parameterTypes, true, false, false, scope, &static_trimmed); //Never `using` arrow functions

	// A template function that refused to be instantiated for this call (see
	// Function::apply_templ_func) is an error even if another function matched, since
	// without the instantiation the call may not resolve to the right function.
	if (auto refused = Function::instantiation_refused)
	{
		refused->function->instantiation_refusal_reported = true;
		if (refused->type)
			handleError(CompileError::Error(&host, fmt::format(
				"Template function '{}' would be instantiated with type '{}', which is nested too deeply (over {} levels) - is it calling itself with ever-growing types?",
				refused->function->name, refused->type->getName(), Function::MAX_TEMPLATE_TYPE_NESTING)));
		else
			handleError(CompileError::Error(&host, fmt::format(
				"Template function '{}' has too many instantiations (over {}) - is it calling itself with ever-changing types?",
				refused->function->name, Function::MAX_TEMPLATE_INSTANTIATIONS)));
		return;
	}

	// Find function with least number of casts.
	vector<Function*> bestFunctions;
	int32_t bestCastCount = parameterTypes.size() + 1;
	for (vector<Function*>::iterator it = functions.begin();
		 it != functions.end(); ++it)
	{
		// Count number of casts.
		Function& function = **it;
		int32_t castCount = 0;
		size_t lowsize = zc_min(parameterTypes.size(), function.paramTypes.size());
		for(size_t i = 0; i < lowsize; ++i)
		{
			DataType const& from = getNaiveType(*parameterTypes[i], scope);
			DataType const& to = getNaiveType(*function.paramTypes[i], scope);
			if (from == to) continue;
			++castCount;
		}

		// If this beats the record, clear results and keep it.
		if (castCount < bestCastCount)
		{
			bestFunctions.clear();
			bestFunctions.push_back(&function);
			bestCastCount = castCount;
		}

		// If this just matches the record, append it.
		else if (castCount == bestCastCount)
			bestFunctions.push_back(&function);
	}
	// We may have failed, but let's check optional parameters first...
	if(bestFunctions.size() > 1)
	{
		auto targSize = parameterTypes.size();
		int32_t bestDiff = -1;
		//Find the best (minimum) difference between the passed param count and function max param count
		for(auto it = bestFunctions.begin(); it != bestFunctions.end(); ++it)
		{
			int32_t maxSize = (*it)->paramTypes.size();
			int32_t diff = maxSize - targSize;
			if(bestDiff < 0 || diff < bestDiff) bestDiff = diff;
		}
		//Remove any functions that don't share the minimum difference.
		for(auto it = bestFunctions.begin(); it != bestFunctions.end();)
		{
			int32_t maxSize = (*it)->paramTypes.size();
			int32_t diff = maxSize - targSize;
			if(diff > bestDiff)
				it = bestFunctions.erase(it);
			else ++it;
		}
	}
	// We may have failed, though namespaces may resolve the issue. Check for namespace closeness.
	if(bestFunctions.size() > 1)
	{
		std::map<Function*, Scope*> bestNSs;
		std::map<Function*, Scope*> bestScripts;
		for (vector<Function*>::const_iterator it = bestFunctions.begin();
		     it != bestFunctions.end(); ++it)
		{
			Scope* ns = NULL;
			Scope* scr = NULL;
			for(Scope* current = (*it)->getInternalScope(); current; current = current->getParent())
			{
				if(!scr && current->isScript())
				{
					scr = current;
				}
				if(current->isNamespace())
				{
					ns = current;
					break;
				}
			}
			bestNSs[*it] = ns;
			bestScripts[*it] = scr;
		}
		Function* bestFound = NULL;
		for(Scope* current = scope; current; current = current->getParent())
		{
			if(current->isScript())
			{
				for (vector<Function*>::const_iterator it = bestFunctions.begin();
				     it != bestFunctions.end(); ++it)
				{
					if(current == bestScripts[*it])
					{
						if(bestFound)
						{
							bestFound = NULL;
							current = NULL;
							break;
						}
						else bestFound = *it;
					}
				}
			}
			else if(current->isNamespace())
			{
				for (vector<Function*>::const_iterator it = bestFunctions.begin();
				     it != bestFunctions.end(); ++it)
				{
					if(current == bestNSs[*it])
					{
						if(bestFound)
						{
							bestFound = NULL;
							current = NULL;
							break;
						}
						else bestFound = *it;
					}
				}
			}
			if(!current) break;
		}
		if(bestFound) //Found a singular best; override the prior calculations, and salvage the call! -V
		{
			bestFunctions.clear();
			bestFunctions.push_back(bestFound);
		}
	}
	// We may have failed, but give higher priority to 'untyped' first...
	if(bestFunctions.size() > 1)
	{
		vector<Function*> newBestFunctions = bestFunctions;
		size_t maxsize = 0;
		for(auto it = newBestFunctions.begin(); it != newBestFunctions.end(); ++it)
		{
			if(maxsize < (*it)->paramTypes.size())
				maxsize = (*it)->paramTypes.size();
		}
		//Remove any strictly-less-specific functions
		for(size_t p = 0; p < maxsize; ++p)
		{
			int flag = 0;
			for(auto it = bestFunctions.begin(); flag != 3 && it != bestFunctions.end();++it)
			{
				auto& pty = (*it)->paramTypes;
				if (pty.size() <= p)
					continue;
				bool ut = pty.at(p)->isUntyped();
				if(ut) flag |= 1;
				else flag |= 2;
			}
			if(flag != 3) continue;
			for(auto it = newBestFunctions.begin(); it != newBestFunctions.end();)
			{
				auto& pty = (*it)->paramTypes;
				if (pty.size() <= p)
				{
					++it;
					continue;
				}
				bool ut = pty.at(p)->isUntyped();
				if (ut) //untyped, keep
				{
					++it;
					continue;
				}
				else if(parameterTypes.size() > p)
				{
					DataType const& from = getNaiveType(*parameterTypes[p], scope);
					DataType const& to = getNaiveType(*pty[p], scope);
					if(from == to) //Exact match, keep
					{
						++it;
						continue;
					}
				}
				//Not exact match, not untyped; junk it.
				it = newBestFunctions.erase(it);
				continue;
			}
			if(newBestFunctions.size() == 0)
				break; //Nothing left to loop on
		}
		if(newBestFunctions.size() > 0) //Don't overwrite if eliminated all
			bestFunctions = newBestFunctions;
	}
	// We failed.
	if (bestFunctions.size() != 1)
	{
		FunctionSignature signature(host.left->asString(), parameterTypes);
		if (bestFunctions.size() == 0)
		{
			if (static_trimmed)
				handleError(CompileError::FuncNotStatic(&host, signature.asString()));
			else
				handleError(CompileError::NoFuncMatch(&host, signature.asString()));
		}
		else
		{
			// Sort to keep order same across platforms.
			std::sort(bestFunctions.begin(), bestFunctions.end(), [](Function* a, Function* b) {
				return a->id < b->id;
			});

			// Build list of function signatures.
			ostringstream oss;
			for (vector<Function*>::const_iterator it = bestFunctions.begin();
			     it != bestFunctions.end(); ++it)
			{
				oss << "        ";
				string namespacenames = "";
				for(Scope* current = (*it)->getInternalScope(); current; current = current->getParent())
				{
					if(!current->isNamespace()) continue;
					NamespaceScope* ns = static_cast<NamespaceScope*>(current);
					namespacenames = ns->namesp->getName() + "::" + namespacenames;
				}
				oss << namespacenames << (*it)->getSignature().asString() << "\n";
			}
			
			handleError(
					CompileError::TooFuncMatch(
							&host,
							signature.asString(),
							oss.str()));
		}
		return;
	}
	
	// Is this a call to a disabled tracing function?
	if (*lookupOption(*scope, CompileOption::OPT_NO_LOGGING)
	    && bestFunctions.front()->isTracing())
	{
		host.disable();
		return;
	}
	
	host.binding = bestFunctions.front();
	Function::use_instantiation(host.binding);
	// A constructor delegating to another constructor calls its delegation entry (see
	// BuildOpcodes::caseExprCall), which is analyzed after the class's constructors.
	if (parsing_user_class == puc_construct && host.binding->getFlag(FUNCFLAG_CONSTRUCTOR) && !host.isConstructor()
		&& !host.binding->delegation_entry)
	{
		// An instantiation of a template constructor is analyzed from its own copy of the
		// template's declaration, so its entry can be too.
		if (host.binding->instantiated_from)
			host.binding->make_delegation_entry(host.binding->clone_instantiation_decl());
		else
		{
			auto it = pristine_ctor_nodes.find(host.binding);
			CHECK(it != pristine_ctor_nodes.end());
			host.binding->make_delegation_entry(std::move(it->second));
			pristine_ctor_nodes.erase(it);
		}
	}
	// `new stack<int>()` yields the instantiated type, not the base class type.
	if (host.isConstructor() && host.ctor_type_arg && receiver_type)
		host.binding->returnType = receiver_type;
	deprecWarn(host.binding, &host, "Function", host.binding->getUnaliasedSignature().asString());
	if(host.binding->getFlag(FUNCFLAG_READ_ONLY))
		handleError(CompileError::ReadOnly(&host, host.binding->getUnaliasedSignature().asString()));

	if (!host.binding->node || host.binding->getFlag(FUNCFLAG_VARARGS))
		return;

	auto num_params = host.binding->paramTypes.size();
	auto num_required_params = host.binding->paramTypes.size() - host.binding->numOptionalParams;
	auto num_provided_params = host.parameters.size();
	auto& optparams = host.binding->node->optparams;

	for (int i = num_provided_params; i < num_params; i++)
	{
		auto* p = optparams[i - num_required_params];
		DataType const* getType = p->getReadType(scope, this);
		if(getType)
			checkCast(*getType, *host.binding->paramTypes[i], &host);
		if(breakRecursion(host)) return;

		auto* new_node = p->clone();
		if (auto p = dynamic_cast<ASTExprCall*>(new_node))
			p->binding = nullptr;
		host.parameters.push_back(new_node);
		visit(new_node, param);
		if(breakRecursion(host)) return;
	}
}

void SemanticAnalyzer::caseExprNegate(ASTExprNegate& host, void*)
{
	if(!host.done)
	{
		if(ASTNumberLiteral* lit = dynamic_cast<ASTNumberLiteral*>(host.operand.get()))
		{
			lit->negate();
			host.done = true;
		}
	}
	analyzeUnaryExpr(host, DataType::FLOAT);
}
void SemanticAnalyzer::caseExprDelete(ASTExprDelete& host, void*)
{
	visit(host.operand.get());
	if (breakRecursion(host)) return;
	
	DataType const* optype = host.operand->getReadType(scope, this);
	if(!optype->isClass())
	{
		handleError(CompileError::BadDelete(&host));
	}
}

void SemanticAnalyzer::caseExprNot(ASTExprNot& host, void*)
{
	while(ASTExprNot* ptr = dynamic_cast<ASTExprNot*>(host.operand.get()))
	{
		host.invert();
		host.operand.reset(ptr->operand.release());
	}
	analyzeUnaryExpr(host, DataType::UNTYPED);
}

void SemanticAnalyzer::caseExprBitNot(ASTExprBitNot& host, void*)
{
	analyzeUnaryExpr(host, DataType::FLOAT);
}

void SemanticAnalyzer::caseExprIncrement(ASTExprIncrement& host, void*)
{
	analyzeIncrement(host);
}

void SemanticAnalyzer::caseExprDecrement(ASTExprDecrement& host, void*)
{
	analyzeIncrement(host);
}

void SemanticAnalyzer::caseExprCast(ASTExprCast& host, void*)
{
	RecursiveVisitor::caseExprCast(host);
	DataType const& castType = host.type->resolve(*scope, this);
	if(!castType.isResolved())
	{
		handleError(
				CompileError::UnresolvedType(
						&host, castType.getName()));
		return;
	}
	if(castType.isAuto())
	{
		handleError(CompileError::IllegalCast(&host, "anything", "auto"));
		return;
	}
}

void SemanticAnalyzer::caseExprAnd(ASTExprAnd& host, void*)
{
	analyzeBinaryExpr(host, DataType::UNTYPED, DataType::UNTYPED);
}

void SemanticAnalyzer::caseExprOr(ASTExprOr& host, void*)
{
	analyzeBinaryExpr(host, DataType::UNTYPED, DataType::UNTYPED);
}

void SemanticAnalyzer::caseExprXOR(ASTExprXOR& host, void*)
{
	analyzeBinaryExpr(host, DataType::UNTYPED, DataType::UNTYPED);
}

void SemanticAnalyzer::caseExprGT(ASTExprGT& host, void*)
{
	analyzeBinaryExpr(host, DataType::FLOAT, DataType::FLOAT);
}

void SemanticAnalyzer::caseExprGE(ASTExprGE& host, void*)
{
	analyzeBinaryExpr(host, DataType::FLOAT, DataType::FLOAT);
}

void SemanticAnalyzer::caseExprLT(ASTExprLT& host, void*)
{
	analyzeBinaryExpr(host, DataType::FLOAT, DataType::FLOAT);
}

void SemanticAnalyzer::caseExprLE(ASTExprLE& host, void*)
{
	analyzeBinaryExpr(host, DataType::FLOAT, DataType::FLOAT);
}

void SemanticAnalyzer::caseExprEQ(ASTExprEQ& host, void*)
{
	RecursiveVisitor::caseExprEQ(host);
	if (breakRecursion(host)) return;

	checkCast(*host.right->getReadType(scope, this), *host.left->getReadType(scope, this), &host, true);
	if (breakRecursion(host)) return;
}

void SemanticAnalyzer::caseExprNE(ASTExprNE& host, void*)
{
	RecursiveVisitor::caseExprNE(host);
	if (breakRecursion(host)) return;

	checkCast(*host.right->getReadType(scope, this), *host.left->getReadType(scope, this), &host, true);
	if (breakRecursion(host)) return;
}

void SemanticAnalyzer::caseExprAppxEQ(ASTExprAppxEQ& host, void*)
{
	analyzeBinaryExpr(host, DataType::FLOAT, DataType::FLOAT);
}

void SemanticAnalyzer::caseExprPlus(ASTExprPlus& host, void*)
{
	analyzeBinaryExpr(host, DataType::FLOAT, DataType::FLOAT);
}

void SemanticAnalyzer::caseExprMinus(ASTExprMinus& host, void*)
{
	analyzeBinaryExpr(host, DataType::FLOAT, DataType::FLOAT);
}

void SemanticAnalyzer::caseExprTimes(ASTExprTimes& host, void*)
{
	analyzeBinaryExpr(host, DataType::FLOAT, DataType::FLOAT);
}

void SemanticAnalyzer::caseExprExpn(ASTExprExpn& host, void*)
{
	analyzeBinaryExpr(host, DataType::FLOAT, DataType::FLOAT);
}

void SemanticAnalyzer::caseExprDivide(ASTExprDivide& host, void*)
{
	analyzeBinaryExpr(host, DataType::FLOAT, DataType::FLOAT);
}

void SemanticAnalyzer::caseExprModulo(ASTExprModulo& host, void*)
{
	analyzeBinaryExpr(host, DataType::FLOAT, DataType::FLOAT);
}

void SemanticAnalyzer::caseExprBitAnd(ASTExprBitAnd& host, void*)
{
	analyzeBinaryExpr(host, DataType::FLOAT, DataType::FLOAT);
}

void SemanticAnalyzer::caseExprBitOr(ASTExprBitOr& host, void*)
{
	analyzeBinaryExpr(host, DataType::FLOAT, DataType::FLOAT);
}

void SemanticAnalyzer::caseExprBitXor(ASTExprBitXor& host, void*)
{
	analyzeBinaryExpr(host, DataType::FLOAT, DataType::FLOAT);
}

void SemanticAnalyzer::caseExprLShift(ASTExprLShift& host, void*)
{
	analyzeBinaryExpr(host, DataType::FLOAT, DataType::FLOAT);
}

void SemanticAnalyzer::caseExprRShift(ASTExprRShift& host, void*)
{
	analyzeBinaryExpr(host, DataType::FLOAT, DataType::FLOAT);
}

void SemanticAnalyzer::caseExprCoalesce(ASTExprCoalesce& host, void*)
{
	visit(host.left.get(), paramRead);
	if (breakRecursion(host)) return;
	
	visit(host.right.get(), paramRead);
	if (breakRecursion(host)) return;
	
    DataType const* rtype = host.right->getReadType(scope, this);
    DataType const* ltype = host.left->getReadType(scope, this);
	if (!rtype)
	{
		handleError(
			CompileError::NoReadType(
				host.right.get(), host.right->asString()));
	}
	if (!ltype)
	{
		handleError(
			CompileError::NoReadType(
				host.left.get(), host.left->asString()));
	}
	if (breakRecursion(host)) return;
	
	checkCast(*rtype, *ltype, &host);
	if (breakRecursion(host)) return;
}

void SemanticAnalyzer::caseExprCoalesceAssign(ASTExprCoalesceAssign& host, void*)
{
	visit(host.left.get(), paramReadWrite);
	if (breakRecursion(host)) return;
	
	visit(host.right.get(), paramRead);
	if (breakRecursion(host)) return;
	
    DataType const* rtype = host.right->getReadType(scope, this);
	if (!rtype)
	{
		handleError(
			CompileError::NoReadType(
				host.right.get(), host.right->asString()));
	}
	if (!host.left->getReadType(scope, this))
	{
		handleError(
			CompileError::NoReadType(
				host.left.get(), host.left->asString()));
	}
    
	DataType const* ltype = host.left->getWriteType(scope, this);
	if (!ltype)
	{
		handleError(
			CompileError::NoWriteType(
				host.left.get(), host.left->asString()));
	}
	if (breakRecursion(host)) return;	
	
	checkCast(*rtype, *ltype, &host);
	if (breakRecursion(host)) return;	

	checkUntrackedObject(&host, *ltype, *host.right, host.left->isTypeIndex());
	if (breakRecursion(host)) return;

	if (ltype->isConstant())
		handleError(CompileError::LValConst(&host, host.left->asString()));
	if (breakRecursion(host)) return;	
}

void SemanticAnalyzer::caseExprTernary(ASTTernaryExpr& host, void*)
{
	visit(host.left.get());
	if (breakRecursion(host)) return;
	checkCast(*host.left->getReadType(scope, this), DataType::UNTYPED, &host);
	if (breakRecursion(host)) return;
	
	visit(host.middle.get());
	if (breakRecursion(host)) return;
	visit(host.right.get());
	if (breakRecursion(host)) return;
	auto mtype = host.middle->getReadType(scope, this);
	auto rtype = host.right->getReadType(scope, this);
	checkCast(*mtype, *rtype, &host);
	if (breakRecursion(host)) return;
	checkCast(*rtype, *mtype, &host);
	if (breakRecursion(host)) return;
}

// Literals

void SemanticAnalyzer::caseStringLiteral(ASTStringLiteral&, void*)
{
}

void SemanticAnalyzer::caseArrayLiteral(ASTArrayLiteral& host, void*)
{
	RecursiveVisitor::caseArrayLiteral(host);
	if (breakRecursion(host)) return;

	// Check that we have some way to determine type.
	if (host.elements.size() == 0 && !host.type)
	{
		handleError(CompileError::EmptyArrayLiteral(&host));
		return;
	}

	// If present, type check the explicit size.
	if (host.size)
	{
		checkCast(*host.size->getReadType(scope, this), DataType::FLOAT,
		          host.size.get());
		if (breakRecursion(host)) return;
	}

	// Don't allow an explicit size if we're part of a declaration.
	if (host.size && host.declaration && hasSize(*host.declaration))
	{
		handleError(CompileError::ArrayLiteralResize(&host));
		return;
	}
	
	bool automatic_type = true;
	// If present, resolve the explicit type.
	if (host.type)
	{
		DataType const& elementType = host.type->resolve(*scope, this);
		if (breakRecursion(*host.type.get())) return;
		if (!elementType.isResolved())
		{
			handleError(
					CompileError::UnresolvedType(
							&host, elementType.getName()));
			return;
		}

		// Disallow void type.
		if (elementType.isVoid())
		{
			handleError(CompileError::BadArrType(&host, host.asString(), elementType.getName()));
			return;
		}
		
		if(!elementType.isAuto())
		{
			host.setReadType(DataTypeArray::create(elementType)); // Convert to array type.
			automatic_type = false;
		}
	}
	if(automatic_type)
	{
		// No explicit type, infer from the elements
		const DataType* type = nullptr;
		for (auto&& node : host.elements)
		{
			auto node_type = node->getReadType(scope, this);
			if (node_type->isUntyped())
				continue;
			
			if(!type)
				type = node_type;
			else type = &node_type->getShared(*type, scope);
			
			if(type->isUntyped())
				break;
		}
		if(!type)
			type = &DataType::UNTYPED;
		if(type->isConstant())
			type = type->getMutType();

		host.setReadType(DataTypeArray::create(*type));
	}

	// If initialized, check that each element can be cast to type.
	// and, if part of a declaration, check for temp values
	for (vector<ASTExpr*>::iterator it = host.elements.begin();
		 it != host.elements.end(); ++it)
	{
		ASTExpr& element = **it;
		checkCast(*element.getReadType(scope, this),
				  host.getReadType(scope, this)->getElementType(), &host);
		if (breakRecursion(host)) return;
	}
}

void SemanticAnalyzer::caseOptionValue(ASTOptionValue&, void*)
{
	/* handled in `ASTOptionValue->getCompileTimeValue()` now
	if (std::optional<int32_t> value = lookupOption(*scope, host.option))
		host.value = value;
	else
		handleError(CompileError::UnknownOption(&host, host.name));*/
}

void SemanticAnalyzer::caseIsIncluded(ASTIsIncluded&, void*)
{}

void SemanticAnalyzer::analyzeUnaryExpr(
		ASTUnaryExpr& host, DataType const& type)
{
	visit(host.operand.get());
	if (breakRecursion(host)) return;
	
	checkCast(*host.operand->getReadType(scope, this), type, &host);
	if (breakRecursion(host)) return;
}

void SemanticAnalyzer::analyzeIncrement(ASTUnaryExpr& host)
{
	visit(host.operand.get(), paramReadWrite);
    if (breakRecursion(host)) return;

	ASTExpr& operand = *host.operand;
	DataType const& ty = *operand.getReadType(scope, this);
    checkCast(ty, DataType::FLOAT, &host);
    if (breakRecursion(host)) return;
	if (ty.isConstant())
		handleError(CompileError::LValConst(&host, operand.asString()));
}

void SemanticAnalyzer::analyzeBinaryExpr(
		ASTBinaryExpr& host, DataType const& leftType,
		DataType const& rightType)
{
	if (!host.supportsBitflags())
	{
		visit(host.left.get());
		if (breakRecursion(host)) return;
		checkCast(*host.left->getReadType(scope, this), leftType, &host);
		if (breakRecursion(host)) return;

		visit(host.right.get());
		if (breakRecursion(host)) return;
		checkCast(*host.right->getReadType(scope, this), rightType, &host);
		
		return;
	}

	visit(host.left.get());
	if (breakRecursion(host)) return;

	auto leftTypeActual = host.left->getReadType(scope, this);
	bool leftIsEnum = leftTypeActual->isEnum();
	if (!leftIsEnum)
	{
		checkCast(*leftTypeActual, leftType, &host);
		if (breakRecursion(host)) return;
	}

	visit(host.right.get());
	if (breakRecursion(host)) return;

	auto rightTypeActual = host.right->getReadType(scope, this);
	bool rightIsEnum = rightTypeActual->isEnum();
	if (!rightIsEnum)
	{
		checkCast(*rightTypeActual, rightType, &host);
		if (breakRecursion(host)) return;
	}

	bool leftIsBitflags = leftTypeActual->isBitflagsEnum();
	bool rightIsBitflags = rightTypeActual->isBitflagsEnum();
	if ((leftIsEnum && rightIsEnum) && (leftIsBitflags || rightIsBitflags) && *leftTypeActual->getMutType() != *rightTypeActual->getMutType())
	{
		handleError(CompileError::Error(&host, fmt::format("Binary operations on bitflags must be on the same type. Instead, got: {}, {}",
			leftTypeActual->getMutType()->getName(), 
			rightTypeActual->getMutType()->getName())));
		return;
	}
}
